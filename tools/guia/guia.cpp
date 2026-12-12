/* Sonatron by DarthPoti - imagenes de la guia (1120x520) con el dibujo real
 * de la tarjeta. uso: guia carpeta_letras portada.jpg data/guia
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "../../src/raster-api.h"
#include <QGuiApplication>
#include <QImage>
#include <QFile>
#include <QDir>
#include <QPainter>
#include <QPainterPath>
#include <QLinearGradient>
#include <cmath>
#include <cstdio>

static QByteArray cov;
static float niv[SN_VIS_BANDAS], pic[SN_VIS_BANDAS];
static const int W = 1120, H = 520;

static QImage tarjeta(int diseno, int tema, int vis, int vc, float escala, int letra = 0, bool es = true)
{
	sn_raster_in in{};
	in.diseno = diseno;
	in.tema = tema;
	in.letra = letra;
	in.escala = escala;
	in.flags = SN_R_PORTADA | SN_R_BARRA | SN_R_APP;
	in.c_fondo = 0x1b1030;
	in.c_acento = 0xffb000;
	in.c_texto = 0xffffff;
	in.titulo = es ? "Neón en la autopista" : "Neon on the highway";
	in.artista = es ? "Ciudad Sintética" : "Synthetic City";
	in.album = "Horizonte 84";
	in.app = "Spotify";
	in.t_ahora = "1:04";
	in.t_total = "3:34";
	in.progreso = 0.3f;
	in.portada = (const uint8_t *)cov.constData();
	in.portada_len = (size_t)cov.size();
	in.portada_hash = 1234;
	in.giro = 33;
	in.aparicion = 1;
	in.vis = vis;
	in.vis_color = vc;
	in.vc1 = 0x00e5ff;
	in.vc2 = 0xff00aa;
	in.niveles = niv;
	in.picos = pic;
	in.rot_sonando = es ? "Sonando en %1" : "Playing on %1";
	in.rot_ahora = es ? "AHORA SUENA" : "NOW PLAYING";
	sn_raster_out o{};
	if (!sn_raster_tarjeta(SN_RASTER_ABI, &in, &o))
		return QImage();
	QImage img(o.rgba, o.ancho, o.alto, o.paso, QImage::Format_RGBA8888_Premultiplied);
	QImage copia = img.copy();
	sn_raster_liberar(&o);
	return copia;
}

static QImage fondo()
{
	QImage im(W, H, QImage::Format_ARGB32_Premultiplied);
	QPainter p(&im);
	QLinearGradient g(0, 0, W, H);
	g.setColorAt(0, QColor("#141b24"));
	g.setColorAt(1, QColor("#0b0f14"));
	p.fillRect(im.rect(), g);
	p.setPen(QColor(255, 255, 255, 10));
	for (int x = 0; x < W; x += 40)
		p.drawLine(x, 0, x, H);
	for (int y = 0; y < H; y += 40)
		p.drawLine(0, y, W, y);
	p.fillRect(0, H - 6, W / 2, 6, QColor("#3e8fd6"));
	p.fillRect(W / 2, H - 6, W / 2, 6, QColor("#d63c4b"));
	return im;
}

static void poner(QPainter &p, const QImage &t, QRectF caja)
{
	if (t.isNull())
		return;
	QSizeF s = t.size();
	s.scale(caja.size(), Qt::KeepAspectRatio);
	if (s.width() > t.width()) /* nunca mas grande que el original x1 */
		s = t.size();
	QRectF r(caja.center().x() - s.width() / 2, caja.center().y() - s.height() / 2, s.width(), s.height());
	p.setRenderHint(QPainter::SmoothPixmapTransform);
	p.drawImage(r, t);
}

static void etiqueta(QPainter &p, QRectF r, const QString &t, int tam = 15, QColor c = QColor("#9fb3c8"))
{
	QFont f("Inter");
	f.setPixelSize(tam);
	f.setWeight(QFont::DemiBold);
	p.setFont(f);
	p.setPen(c);
	p.drawText(r, Qt::AlignHCenter | Qt::AlignTop, t);
}

static void menu(QPainter &p, bool es)
{
	/* menu Herramientas › CodePoti › Sonatron dibujado a mano */
	QFont f("Inter");
	f.setPixelSize(17);
	p.setFont(f);
	auto caja = [&](QRectF r) {
		p.setPen(QColor("#2b3542"));
		p.setBrush(QColor("#1d242d"));
		p.drawRoundedRect(r, 6, 6);
	};
	QStringList m1 = {es ? "CodePoti" : "CodePoti", es ? "Filtros automáticos de escena" : "Auto scene switcher",
			  es ? "Captura de pantalla" : "Screenshot", "Scripts"};
	QStringList m2 = {"Clipatron", "Movetron", "Sonatron", "TotalChatron"};
	QStringList m3 = {es ? "Añadir la tarjeta a la escena" : "Add the card to the scene",
			  es ? "Cambiar diseño y colores" : "Change design and colors", es ? "Guía de uso" : "User guide"};
	p.setPen(QColor("#e6ebf0"));
	p.drawText(QRectF(40, 40, 200, 30), es ? "Herramientas" : "Tools");
	QRectF a(40, 72, 300, 4 * 40 + 12), b(338, 72, 200, 4 * 40 + 12), c(536, 152, 330, 3 * 40 + 12);
	caja(a);
	caja(b);
	caja(c);
	auto filas = [&](QRectF r, const QStringList &l, int marcada, bool flecha) {
		for (int i = 0; i < l.size(); i++) {
			QRectF fr(r.x() + 6, r.y() + 6 + i * 40, r.width() - 12, 40);
			if (i == marcada) {
				p.setPen(Qt::NoPen);
				p.setBrush(QColor("#3e8fd6"));
				p.drawRoundedRect(fr, 4, 4);
			}
			p.setPen(i == marcada ? QColor("#ffffff") : QColor("#c9d3dd"));
			p.drawText(fr.adjusted(14, 0, -10, 0), Qt::AlignVCenter | Qt::AlignLeft, l[i]);
			if (flecha && i == marcada)
				p.drawText(fr.adjusted(0, 0, -10, 0), Qt::AlignVCenter | Qt::AlignRight, "›");
		}
	};
	filas(a, m1, 0, true);
	filas(b, m2, 2, true);
	filas(c, m3, 0, false);
}

int main(int argc, char **argv)
{
	qputenv("QT_QPA_PLATFORM", "offscreen");
	QGuiApplication app(argc, argv);
	if (argc < 4)
		return 2;
	sn_raster_letras(SN_RASTER_ABI, argv[1]);
	QFile f(QString::fromUtf8(argv[2]));
	if (f.open(QIODevice::ReadOnly))
		cov = f.readAll();
	for (int i = 0; i < SN_VIS_BANDAS; i++) {
		niv[i] = 35 + 58 * std::fabs(std::sin(i * 0.55 + 0.4)) * (1 - i / 60.0);
		pic[i] = std::min(100.0f, niv[i] + 10);
	}
	QString base = QString::fromUtf8(argv[3]);
	for (int l = 0; l < 2; l++) {
		bool es = l == 0;
		QString dir = base + (es ? "/es" : "/en");
		QDir().mkpath(dir);

		/* 1: bienvenida */
		{
			QImage im = fondo();
			QPainter p(&im);
			poner(p, tarjeta(SN_D_TARJETA, SN_T_MARCA, SN_V_BARRAS, SN_VC_TARJETA, 1.6f, 0, es), QRectF(40, 30, 1040, 440));
			p.end();
			im.save(dir + "/paso-1.png");
		}
		/* 2: menu */
		{
			QImage im = fondo();
			QPainter p(&im);
			p.setRenderHint(QPainter::Antialiasing);
			menu(p, es);
			poner(p, tarjeta(SN_D_BARRA, SN_T_MARCA, SN_V_BARRAS, SN_VC_TARJETA, 1.0f, 0, es), QRectF(560, 330, 520, 150));
			p.end();
			im.save(dir + "/paso-2.png");
		}
		/* 3: los 7 disenos (y novedades) */
		{
			QImage im = fondo();
			QPainter p(&im);
			p.setRenderHint(QPainter::Antialiasing);
			struct {
				int d;
				const char *es, *en;
				QRectF r;
			} c[] = {
				{SN_D_TARJETA, "Tarjeta", "Card", QRectF(20, 14, 330, 160)},
				{SN_D_BARRA, "Barra", "Bar", QRectF(370, 14, 380, 76)},
				{SN_D_VINILO, "Vinilo", "Vinyl", QRectF(370, 118, 380, 118)},
				{SN_D_MINI, "Mini", "Mini", QRectF(770, 14, 330, 50)},
				{SN_D_HOLO, "Holograma", "Hologram", QRectF(770, 96, 330, 100)},
				{SN_D_VERTICAL, "Vertical", "Vertical", QRectF(20, 206, 330, 270)},
				{SN_D_TEXTO, "Solo texto", "Text only", QRectF(370, 300, 730, 90)},
			};
			for (auto &x : c) {
				poner(p, tarjeta(x.d, SN_T_MARCA, SN_V_BARRAS, SN_VC_TARJETA, 1.0f, 0, es), x.r);
				etiqueta(p, QRectF(x.r.x(), x.r.bottom() + 2, x.r.width(), 22), es ? x.es : x.en);
			}
			p.end();
			im.save(dir + "/paso-3.png");
			im.save(dir + "/novedades.png");
		}
		/* 4: temas */
		{
			QImage im = fondo();
			QPainter p(&im);
			const char *nes[] = {"Gama Tron", "De la carátula", "Rojo táctico", "Claro", "Cristal", "A tu gusto"};
			const char *nen[] = {"Tron range", "From the cover", "Tactical red", "Light", "Glass", "Custom"};
			for (int t = 0; t < SN_T_N; t++) {
				QRectF r(20 + (t % 3) * 365, 20 + (t / 3) * 245, 350, 200);
				poner(p, tarjeta(SN_D_TARJETA, t, SN_V_BARRAS, SN_VC_TARJETA, 0.78f, t % SN_L_N, es), r);
				etiqueta(p, QRectF(r.x(), r.bottom() + 2, r.width(), 22), es ? nes[t] : nen[t]);
			}
			p.end();
			im.save(dir + "/paso-4.png");
		}
		/* 5: visualizador */
		{
			QImage im = fondo();
			QPainter p(&im);
			const char *nes[] = {"Barras", "Espejo", "Puntos", "Onda"};
			const char *nen[] = {"Bars", "Mirror", "Dots", "Wave"};
			int col[] = {SN_VC_TARJETA, SN_VC_AZULROJO, SN_VC_ARCOIRIS, SN_VC_PROPIO};
			for (int v = 0; v < 4; v++) {
				QRectF r(20 + (v % 2) * 545, 20 + (v / 2) * 245, 535, 200);
				poner(p, tarjeta(SN_D_TARJETA, SN_T_MARCA, v + 1, col[v], 0.95f, 0, es), r);
				etiqueta(p, QRectF(r.x(), r.bottom() + 2, r.width(), 22), es ? nes[v] : nen[v]);
			}
			p.end();
			im.save(dir + "/paso-5.png");
		}
		/* 6: controles */
		{
			QImage im = fondo();
			QPainter p(&im);
			p.setRenderHint(QPainter::Antialiasing);
			poner(p, tarjeta(SN_D_VINILO, SN_T_MARCA, SN_V_ONDA, SN_VC_AZULROJO, 1.3f, 0, es), QRectF(40, 30, 1040, 230));
			QStringList k = es ? QStringList{"Pausa / seguir", "Siguiente", "Anterior", "Historial del directo"}
					   : QStringList{"Play / pause", "Next", "Previous", "Stream song history"};
			QFont fo("Inter");
			fo.setPixelSize(20);
			fo.setWeight(QFont::DemiBold);
			p.setFont(fo);
			for (int i = 0; i < k.size(); i++) {
				QRectF r(70 + i * 250, 330, 230, 64);
				p.setPen(QColor(i % 2 ? "#d63c4b" : "#3e8fd6"));
				p.setBrush(QColor("#1d242d"));
				p.drawRoundedRect(r, 10, 10);
				p.setPen(QColor("#e6ebf0"));
				p.drawText(r, Qt::AlignCenter, k[i]);
			}
			p.end();
			im.save(dir + "/paso-6.png");
		}
	}
	printf("guia lista\n");
	return 0;
}
