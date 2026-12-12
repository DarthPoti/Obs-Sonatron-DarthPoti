/* Sonatron by DarthPoti - dibuja todos los diseños a PNG (pruebas y guia)
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 * uso: raster_demo carpeta_letras portada.jpg carpeta_salida */
#include "../src/raster-api.h"
#include <QGuiApplication>
#include <QImage>
#include <QFile>
#include <QPainter>
#include <cmath>
#include <cstdio>

int main(int argc, char **argv)
{
	qputenv("QT_QPA_PLATFORM", "offscreen");
	QGuiApplication app(argc, argv);
	if (argc < 4)
		return 2;
	printf("letras: %d\n", sn_raster_letras(SN_RASTER_ABI, argv[1]));
	QFile f(QString::fromUtf8(argv[2]));
	QByteArray cov;
	if (f.open(QIODevice::ReadOnly))
		cov = f.readAll();
	float niv[SN_VIS_BANDAS], pic[SN_VIS_BANDAS];
	for (int i = 0; i < SN_VIS_BANDAS; i++) {
		niv[i] = 30 + 60 * std::fabs(std::sin(i * 0.7)) * (1 - i / 64.0);
		pic[i] = std::min(100.0f, niv[i] + 12);
	}
	static const char *nd[] = {"barra", "tarjeta", "vinilo", "mini", "vertical", "holograma", "texto"};
	int bad = 0;
	for (int di = 0; di < SN_D_N; di++)
		for (int te = 0; te < SN_T_N; te++) {
			sn_raster_in in{};
			in.diseno = di;
			in.tema = te;
			in.letra = di % SN_L_N;
			in.escala = 1.0f;
			in.flags = SN_R_PORTADA | SN_R_BARRA | SN_R_APP | SN_R_ALBUM | (te == 0 ? SN_R_BRILLO : 0);
			in.c_fondo = 0x1b1030;
			in.c_acento = 0xffb000;
			in.c_texto = 0xffffff;
			in.titulo = "Neón en la autopista";
			in.artista = "Ciudad Sintética";
			in.album = "Horizonte 84";
			in.app = "Spotify";
			in.t_ahora = "1:04";
			in.t_total = "3:34";
			in.progreso = 0.3f;
			in.portada = (const uint8_t *)cov.constData();
			in.portada_len = (size_t)cov.size();
			in.portada_hash = cov.isEmpty() ? 0 : 1234;
			in.giro = 33;
			in.aparicion = 1;
			in.vis = 1 + (te % 4);
			in.vis_color = te;
			in.vc1 = 0x00e5ff;
			in.vc2 = 0xff00aa;
			in.niveles = niv;
			in.picos = pic;
			sn_raster_out o{};
			if (!sn_raster_tarjeta(SN_RASTER_ABI, &in, &o)) {
				bad++;
				continue;
			}
			QImage img(o.rgba, o.ancho, o.alto, o.paso, QImage::Format_RGBA8888_Premultiplied);
			/* fondo de escena para ver la transparencia */
			QImage fondo(o.ancho + 40, o.alto + 40, QImage::Format_ARGB32_Premultiplied);
			fondo.fill(QColor(0x2d, 0x3f, 0x63));
			QPainter p(&fondo);
			p.drawImage(20, 20, img);
			p.end();
			char nombre[512];
			snprintf(nombre, sizeof(nombre), "%s/%s-%d.png", argv[3], nd[di], te);
			fondo.save(QString::fromUtf8(nombre));
			sn_raster_liberar(&o);
		}
	printf("fallos: %d\n", bad);
	return bad ? 1 : 0;
}
