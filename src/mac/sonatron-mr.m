/*
 * Sonatron by DarthPoti - ayudante de macOS para leer «Now Playing»
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Biblioteca que se carga dentro de /usr/bin/perl (ver data/sonatron-mr.pl).
 * perl es un programa del sistema y macOS 15.4+ le deja usar MediaRemote,
 * cosa que ya no deja a OBS ni a ningun programa normal. Lee la cancion de
 * la app que este sonando (Spotify, Música, Safari, Chrome, TIDAL...), la
 * escribe como una linea JSON por cada cambio y ejecuta las ordenes que le
 * llegan por la entrada. Cuando la entrada se cierra (OBS se cierra), sale.
 *
 * Compilar: clang -dynamiclib -fobjc-arc -framework Foundation -framework AppKit
 *           -arch arm64 -arch x86_64 sonatron-mr.m -o sonatron-mr.dylib
 */
#import <AppKit/AppKit.h>
#import <Foundation/Foundation.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef void (*MRRegistrar)(dispatch_queue_t);
typedef void (*MRPedirInfo)(dispatch_queue_t, void (^)(NSDictionary *));
typedef void (*MRPedirPID)(dispatch_queue_t, void (^)(int));
typedef void (*MRPedirSonando)(dispatch_queue_t, void (^)(BOOL));
typedef Boolean (*MRMandar)(int, NSDictionary *);
typedef void (*MRPonerTiempo)(double);

static MRRegistrar mr_registrar;
static MRPedirInfo mr_info;
static MRPedirPID mr_pid;
static MRPedirSonando mr_sonando;
static MRMandar mr_mandar;
static MRPonerTiempo mr_tiempo;
static dispatch_queue_t cola;
static NSData *ult_portada = nil;
static NSString *ult_clave = nil;
static NSString *ult_linea = nil;
static BOOL habia = NO;

static void escribir(NSDictionary *d)
{
	NSData *j = [NSJSONSerialization dataWithJSONObject:d options:0 error:nil];
	if (!j)
		return;
	fwrite(j.bytes, 1, j.length, stdout);
	fputc('\n', stdout);
	fflush(stdout);
}

static NSString *texto(NSDictionary *info, NSString *clave)
{
	id v = info[clave];
	return [v isKindOfClass:[NSString class]] ? v : @"";
}

static void pedir(void)
{
	if (!mr_info)
		return;
	mr_info(cola, ^(NSDictionary *info) {
		if (!info || info.count == 0) {
			if (habia)
				escribir(@{@"t": @"nada"});
			habia = NO;
			ult_linea = nil;
			return;
		}
		void (^seguir)(int) = ^(int pid) {
			NSString *app = @"", *bundle = @"";
			NSRunningApplication *ra = pid > 0 ? [NSRunningApplication runningApplicationWithProcessIdentifier:pid] : nil;
			if (ra) {
				app = ra.localizedName ?: @"";
				bundle = ra.bundleIdentifier ?: @"";
			}
			NSString *titulo = texto(info, @"kMRMediaRemoteNowPlayingInfoTitle");
			NSString *artista = texto(info, @"kMRMediaRemoteNowPlayingInfoArtist");
			NSString *album = texto(info, @"kMRMediaRemoteNowPlayingInfoAlbum");
			double rate = [info[@"kMRMediaRemoteNowPlayingInfoPlaybackRate"] doubleValue];
			double dur = [info[@"kMRMediaRemoteNowPlayingInfoDuration"] doubleValue];
			double pos = -1;
			id el = info[@"kMRMediaRemoteNowPlayingInfoElapsedTime"];
			if (el) {
				pos = [el doubleValue];
				NSDate *ts = info[@"kMRMediaRemoteNowPlayingInfoTimestamp"];
				if (rate > 0 && [ts isKindOfClass:[NSDate class]])
					pos += -[ts timeIntervalSinceNow] * rate;
			}
			void (^fin)(BOOL) = ^(BOOL sonando) {
				NSMutableDictionary *d = [@{
					@"t": @"pista",
					@"id": bundle.length ? bundle : app,
					@"app": app,
					@"titulo": titulo,
					@"artista": artista,
					@"album": album,
					@"estado": @(sonando || rate > 0 ? 1 : 2),
					@"pos": @((long long)(pos * 1000)),
					@"dur": @((long long)(dur * 1000)),
				} mutableCopy];
				NSString *clave = [NSString stringWithFormat:@"%@\x1f%@\x1f%@", bundle, titulo, artista];
				id data = info[@"kMRMediaRemoteNowPlayingInfoArtworkData"];
				BOOL otra = !ult_clave || ![clave isEqualToString:ult_clave];
				if ([data isKindOfClass:[NSData class]] && [data length] > 0) {
					if (otra || !ult_portada || ![data isEqualToData:ult_portada]) {
						d[@"portada"] = [data base64EncodedStringWithOptions:0];
						d[@"mime"] = texto(info, @"kMRMediaRemoteNowPlayingInfoArtworkMIMEType");
						ult_portada = data;
					}
				} else if (otra || ult_portada) {
					d[@"sin_portada"] = @1;
					ult_portada = nil;
				}
				ult_clave = clave;
				/* no repetir lineas iguales (salvo la posicion, que se
				 * manda si cambia el estado o se salta) */
				NSString *resumen = [NSString stringWithFormat:@"%@|%@|%lld", clave, d[@"estado"],
									       (long long)(pos / 2)];
				if (d[@"portada"] || d[@"sin_portada"] || !ult_linea || ![resumen isEqualToString:ult_linea])
					escribir(d);
				ult_linea = resumen;
				habia = YES;
			};
			if (mr_sonando)
				mr_sonando(cola, fin);
			else
				fin(rate > 0);
		};
		if (mr_pid)
			mr_pid(cola, seguir);
		else
			seguir(0);
	});
}

static void leer_ordenes(void)
{
	char linea[256];
	while (fgets(linea, sizeof(linea), stdin)) {
		if (!strncmp(linea, "toggle", 6))
			mr_mandar(2, nil);
		else if (!strncmp(linea, "play", 4))
			mr_mandar(0, nil);
		else if (!strncmp(linea, "pause", 5))
			mr_mandar(1, nil);
		else if (!strncmp(linea, "next", 4))
			mr_mandar(4, nil);
		else if (!strncmp(linea, "prev", 4))
			mr_mandar(5, nil);
		else if (!strncmp(linea, "seek ", 5) && mr_tiempo)
			mr_tiempo(atof(linea + 5) / 1000.0);
		else if (!strncmp(linea, "get", 3))
			dispatch_async(cola, ^{
				ult_linea = nil;
				pedir();
			});
	}
	/* entrada cerrada: OBS se ha cerrado o ha parado el lector */
	exit(0);
}

/* Punto de entrada: perl lo llama como una funcion XS(pTHX_ CV*). Nunca vuelve. */
__attribute__((visibility("default"))) void sonatron_mr_principal(void *interprete, void *cv)
{
	(void)interprete;
	(void)cv;
	@autoreleasepool {
		setvbuf(stdout, NULL, _IOFBF, 1 << 16);
		void *h = dlopen("/System/Library/PrivateFrameworks/MediaRemote.framework/MediaRemote", RTLD_NOW);
		if (!h) {
			escribir(@{@"t": @"error", @"msg": @"no se pudo cargar MediaRemote"});
			exit(2);
		}
		mr_registrar = (MRRegistrar)dlsym(h, "MRMediaRemoteRegisterForNowPlayingNotifications");
		mr_info = (MRPedirInfo)dlsym(h, "MRMediaRemoteGetNowPlayingInfo");
		mr_pid = (MRPedirPID)dlsym(h, "MRMediaRemoteGetNowPlayingApplicationPID");
		mr_sonando = (MRPedirSonando)dlsym(h, "MRMediaRemoteGetNowPlayingApplicationIsPlaying");
		mr_mandar = (MRMandar)dlsym(h, "MRMediaRemoteSendCommand");
		mr_tiempo = (MRPonerTiempo)dlsym(h, "MRMediaRemoteSetElapsedTime");
		if (!mr_registrar || !mr_info || !mr_mandar) {
			escribir(@{@"t": @"error", @"msg": @"MediaRemote sin las funciones esperadas"});
			exit(3);
		}
		cola = dispatch_queue_create("com.darthpoti.sonatron.mr", DISPATCH_QUEUE_SERIAL);
		mr_registrar(cola);
		NSArray *avisos = @[
			@"kMRMediaRemoteNowPlayingInfoDidChangeNotification",
			@"kMRMediaRemoteNowPlayingApplicationIsPlayingDidChangeNotification",
			@"kMRMediaRemoteNowPlayingApplicationDidChangeNotification",
		];
		for (NSString *n in avisos)
			[[NSNotificationCenter defaultCenter] addObserverForName:n
									  object:nil
									   queue:nil
								      usingBlock:^(NSNotification *x) {
									      dispatch_async(cola, ^{
										      pedir();
									      });
								      }];
		NSOperatingSystemVersion v = [[NSProcessInfo processInfo] operatingSystemVersion];
		escribir(@{
			@"t": @"listo",
			@"info": [NSString stringWithFormat:@"macOS %ld.%ld.%ld", (long)v.majorVersion,
							   (long)v.minorVersion, (long)v.patchVersion]
		});
		dispatch_async(cola, ^{
			pedir();
		});
		/* corregir la posicion cada 10 s (no hay aviso de posicion) */
		dispatch_source_t t = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, cola);
		dispatch_source_set_timer(t, dispatch_time(DISPATCH_TIME_NOW, 10ull * NSEC_PER_SEC), 10ull * NSEC_PER_SEC,
					  NSEC_PER_SEC);
		dispatch_source_set_event_handler(t, ^{
			pedir();
		});
		dispatch_resume(t);
		[NSThread detachNewThreadWithBlock:^{
			leer_ordenes();
		}];
		CFRunLoopRun();
	}
	exit(0);
}
