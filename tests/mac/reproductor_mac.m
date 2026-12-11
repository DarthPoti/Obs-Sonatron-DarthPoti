/* Sonatron by DarthPoti - reproductor falso para «Now Playing» (macOS)
 *
 * Reproduce un tono flojo con AVAudioPlayer y publica la cancion en
 * MPNowPlayingInfoCenter, como hacen las apps de musica. Cambia de cancion
 * cada N segundos y escribe las ordenes que recibe («ORDEN next»).
 * uso: reproductor_mac archivo.wav segundos_por_cancion segundos_totales
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later */
#import <AVFoundation/AVFoundation.h>
#import <AppKit/AppKit.h>
#import <Foundation/Foundation.h>
#import <MediaPlayer/MediaPlayer.h>

static NSArray *canciones;
static int actual = 0;
static BOOL sonando = YES;
static AVAudioPlayer *jugador;

static void publicar(void)
{
	NSArray *c = canciones[actual];
	NSImage *img = [[NSImage alloc] initWithSize:NSMakeSize(64, 64)];
	[img lockFocus];
	[[NSColor colorWithRed:0.24 green:0.56 blue:0.84 alpha:1] setFill];
	NSRectFill(NSMakeRect(0, 0, 64, 64));
	[img unlockFocus];
	MPMediaItemArtwork *art = [[MPMediaItemArtwork alloc] initWithBoundsSize:img.size
								 requestHandler:^NSImage *(CGSize s) {
									 return img;
								 }];
	[MPNowPlayingInfoCenter defaultCenter].nowPlayingInfo = @{
		MPMediaItemPropertyArtist: c[0],
		MPMediaItemPropertyTitle: c[1],
		MPMediaItemPropertyAlbumTitle: @"Prueba gama Tron",
		MPMediaItemPropertyPlaybackDuration: @200,
		MPNowPlayingInfoPropertyElapsedPlaybackTime: @(jugador.currentTime),
		MPNowPlayingInfoPropertyPlaybackRate: @(sonando ? 1.0 : 0.0),
		MPMediaItemPropertyArtwork: art,
	};
	[MPNowPlayingInfoCenter defaultCenter].playbackState =
		sonando ? MPNowPlayingPlaybackStatePlaying : MPNowPlayingPlaybackStatePaused;
	printf("EMITE %s - %s (%s)\n", [c[0] UTF8String], [c[1] UTF8String], sonando ? "sonando" : "pausa");
	fflush(stdout);
}

int main(int argc, char **argv)
{
	@autoreleasepool {
		if (argc < 4)
			return 2;
		int cada = atoi(argv[2]), total = atoi(argv[3]);
		canciones = @[
			@[@"Rosalía", @"Despechá"], @[@"Queen", @"Bohemian Rhapsody"], @[@"Bad Bunny", @"Tití Me Preguntó"],
			@[@"Estopa", @"Como Camarón"]
		];
		[NSApplication sharedApplication];
		NSError *err = nil;
		jugador = [[AVAudioPlayer alloc] initWithContentsOfURL:[NSURL fileURLWithPath:@(argv[1])] error:&err];
		if (!jugador)
			printf("AVISO: no suena audio (%s); sigo solo con Now Playing\n", [[err description] UTF8String]);
		jugador.numberOfLoops = -1;
		jugador.volume = 0.05;
		[jugador play];
		MPRemoteCommandCenter *cc = [MPRemoteCommandCenter sharedCommandCenter];
		[cc.togglePlayPauseCommand addTargetWithHandler:^MPRemoteCommandHandlerStatus(MPRemoteCommandEvent *e) {
			printf("ORDEN toggle\n");
			sonando = !sonando;
			if (sonando)
				[jugador play];
			else
				[jugador pause];
			publicar();
			return MPRemoteCommandHandlerStatusSuccess;
		}];
		[cc.playCommand addTargetWithHandler:^MPRemoteCommandHandlerStatus(MPRemoteCommandEvent *e) {
			printf("ORDEN play\n");
			sonando = YES;
			[jugador play];
			publicar();
			return MPRemoteCommandHandlerStatusSuccess;
		}];
		[cc.pauseCommand addTargetWithHandler:^MPRemoteCommandHandlerStatus(MPRemoteCommandEvent *e) {
			printf("ORDEN pause\n");
			sonando = NO;
			[jugador pause];
			publicar();
			return MPRemoteCommandHandlerStatusSuccess;
		}];
		[cc.nextTrackCommand addTargetWithHandler:^MPRemoteCommandHandlerStatus(MPRemoteCommandEvent *e) {
			printf("ORDEN next\n");
			actual = (actual + 1) % 4;
			publicar();
			return MPRemoteCommandHandlerStatusSuccess;
		}];
		[cc.previousTrackCommand addTargetWithHandler:^MPRemoteCommandHandlerStatus(MPRemoteCommandEvent *e) {
			printf("ORDEN prev\n");
			actual = (actual + 3) % 4;
			publicar();
			return MPRemoteCommandHandlerStatusSuccess;
		}];
		publicar();
		printf("LISTO\n");
		fflush(stdout);
		NSDate *t0 = [NSDate date], *ult = [NSDate date];
		while (-[t0 timeIntervalSinceNow] < total) {
			[[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.1]];
			if (cada > 0 && -[ult timeIntervalSinceNow] >= cada) {
				ult = [NSDate date];
				actual = (actual + 1) % 4;
				publicar();
			}
		}
	}
	return 0;
}
