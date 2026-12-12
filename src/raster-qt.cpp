/*
 * Sonatron by DarthPoti - dibujo de la tarjeta con Qt
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * 7 diseños gama Tron (barra, tarjeta, vinilo, mini, vertical, holograma y
 * solo texto), 6 juegos de colores, 4 letras y el visualizador (barras,
 * espejo, puntos y onda). Se llama desde el hilo de dibujo de cada fuente,
 * nunca desde el hilo grafico de OBS: QPainter sobre QImage vale en
 * cualquier hilo. Sin Q_OBJECT (no hace falta moc).
 */
#include "raster-api.h"

#include <QByteArray>
#include <QColor>
#include <QDir>
#include <QFont>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QFontMetricsF>
#include <QImage>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QConicalGradient>
#include <QString>
#include <QStringList>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <mutex>

namespace {

struct Base {
	int w, h;
};
const Base BASE[SN_D_N] = {
	{480, 84},  /* barra */
	{440, 204}, /* tarjeta */
	{480, 150}, /* vinilo */
	{340, 52},  /* mini */
	{240, 404}, /* vertical */
	{460, 132}, /* holograma */
	{760, 96},  /* solo texto */
};

struct Tema {
	QColor fondo, tinta, sub, acento, acento2;
};

/* portada decodificada y su color dominante (cache de la ultima) */
std::mutex cache_mtx;
uint32_t cache_hash = 0;
QImage cache_img;
QColor cache_color;

QColor dominante(const QImage &img)
{
	QImage p = img.scaled(24, 24, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32);
	double r = 0, g = 0, b = 0, peso = 0;
	for (int y = 0; y < p.height(); y++)
		for (int x = 0; x < p.width(); x++) {
			QColor c = QColor::fromRgb(p.pixel(x, y));
			double s = c.hsvSaturationF(), v = c.valueF();
			double w = s * s * v + 0.01;
			r += c.redF() * w;
			g += c.greenF() * w;
			b += c.blueF() * w;
			peso += w;
		}
	QColor c = QColor::fromRgbF(r / peso, g / peso, b / peso);
	if (c.hsvSaturationF() < 0.12)
		return QColor(0x3e, 0x8f, 0xd6);
	return c;
}

bool portada(const sn_raster_in *in, QImage *img, QColor *color)
{
	if (!in->portada || !in->portada_len || !in->portada_hash)
		return false;
	std::lock_guard<std::mutex> l(cache_mtx);
	if (cache_hash != in->portada_hash) {
		QImage i;
		if (!i.loadFromData(reinterpret_cast<const uchar *>(in->portada), (int)std::min<size_t>(in->portada_len, 64u << 20)))
			return false;
		if (i.width() > 600 || i.height() > 600)
			i = i.scaled(600, 600, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
		cache_img = i.convertToFormat(QImage::Format_ARGB32_Premultiplied);
		cache_color = dominante(cache_img);
		cache_hash = in->portada_hash;
	}
	*img = cache_img; /* copia barata (implicitamente compartida) */
	*color = cache_color;
	return true;
}

QColor rgb(uint32_t c, int a = 255)
{
	return QColor((c >> 16) & 0xff, (c >> 8) & 0xff, c & 0xff, a);
}

Tema tema(const sn_raster_in *in, const QColor &dom)
{
	switch (in->tema) {
	case SN_T_CARATULA: {
		float h = dom.hsvHueF(), s = dom.hsvSaturationF();
		if (h < 0)
			h = 0.58f;
		QColor fondo = QColor::fromHsvF(h, std::min(1.0f, s * 0.65f), 0.16f, 0.92f);
		QColor acento = QColor::fromHsvF(h, std::max(0.55f, s), std::max(0.85f, (float)dom.valueF()));
		return {fondo, QColor(0xf2, 0xf4, 0xf7), QColor(0xc3, 0xca, 0xd3), acento, acento};
	}
	case SN_T_ROJO:
		return {QColor(32, 14, 18, 235), QColor(0xf3, 0xe6, 0xe8), QColor(0xcd, 0xaa, 0xb0), QColor(0xcf, 0x46, 0x55),
			QColor(0x3e, 0x8f, 0xd6)};
	case SN_T_CLARO:
		return {QColor(245, 247, 250, 245), QColor(0x1a, 0x21, 0x2b), QColor(0x56, 0x62, 0x73), QColor(0x2f, 0x7c, 0xc4),
			QColor(0xcf, 0x46, 0x55)};
	case SN_T_CRISTAL:
		return {QColor(10, 14, 20, 90), QColor(255, 255, 255), QColor(0xdf, 0xe6, 0xee), QColor(0x3e, 0x8f, 0xd6),
			QColor(0xcf, 0x46, 0x55)};
	case SN_T_PROPIO: {
		QColor t = rgb(in->c_texto);
		QColor s = t;
		s.setAlpha(190);
		return {rgb(in->c_fondo, 235), t, s, rgb(in->c_acento), rgb(in->c_acento)};
	}
	default:
		return {QColor(17, 22, 29, 235), QColor(0xe6, 0xeb, 0xf0), QColor(0x9f, 0xb0, 0xc2), QColor(0x3e, 0x8f, 0xd6),
			QColor(0xcf, 0x46, 0x55)};
	}
}

QString familia(int letra)
{
	switch (letra) {
	case SN_L_INTER:
		return QStringLiteral("Inter");
	case SN_L_RAJDHANI:
		return QStringLiteral("Rajdhani");
	case SN_L_AUDIOWIDE:
		return QStringLiteral("Audiowide");
	default:
		return QStringLiteral("Oswald");
	}
}

QFont letra_titulo(int letra, double px)
{
	QFont f(familia(letra));
	f.setPixelSize(std::max(1, (int)std::lround(px)));
	f.setWeight(letra == SN_L_AUDIOWIDE ? QFont::Normal : QFont::Bold);
	f.setHintingPreference(QFont::PreferNoHinting);
	return f;
}

QFont letra_texto(int letra, double px, bool negrita = false)
{
	/* Oswald y Audiowide solo se usan en titulos; el resto del texto en Inter
	 * (o Rajdhani si es la elegida, que tiene peso medio) */
	QFont f(letra == SN_L_RAJDHANI ? QStringLiteral("Rajdhani") : QStringLiteral("Inter"));
	f.setPixelSize(std::max(1, (int)std::lround(letra == SN_L_RAJDHANI ? px * 1.12 : px)));
	f.setWeight(negrita ? QFont::DemiBold : (letra == SN_L_RAJDHANI ? QFont::Medium : QFont::Normal));
	f.setHintingPreference(QFont::PreferNoHinting);
	return f;
}

void texto(QPainter &p, const QRectF &r, const QFont &f, const QColor &c, const QString &s,
	   Qt::Alignment al = Qt::AlignLeft | Qt::AlignVCenter)
{
	if (s.isEmpty())
		return;
	p.setFont(f);
	p.setPen(c);
	QFontMetricsF fm(f);
	p.drawText(r, al | Qt::TextSingleLine, fm.elidedText(s, Qt::ElideRight, r.width()));
}

QString q(const char *s)
{
	return QString::fromUtf8(s ? s : "");
}

/* ---------------- visualizador ---------------- */

QColor color_vis(const sn_raster_in *in, const Tema &t, const QColor &dom, double x)
{
	auto mezcla = [](const QColor &a, const QColor &b, double k) {
		return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * k, a.greenF() + (b.greenF() - a.greenF()) * k,
					a.blueF() + (b.blueF() - a.blueF()) * k);
	};
	switch (in->vis_color) {
	case SN_VC_AZULROJO:
		return mezcla(QColor(0x3e, 0x8f, 0xd6), QColor(0xcf, 0x46, 0x55), x);
	case SN_VC_ARCOIRIS:
		return QColor::fromHslF(std::fmod(1.0 + (200.0 - x * 230.0) / 360.0, 1.0), 0.85, 0.60);
	case SN_VC_CARATULA: {
		QColor d = QColor::fromHsvF(dom.hsvHueF() < 0 ? 0.58f : dom.hsvHueF(), std::max(0.5f, (float)dom.hsvSaturationF()),
					    0.95f);
		return mezcla(d, Qt::white, x * 0.35);
	}
	case SN_VC_BLANCO:
		return Qt::white;
	case SN_VC_PROPIO:
		return mezcla(rgb(in->vc1), rgb(in->vc2), x);
	default:
		return t.acento;
	}
}

void visualizador(QPainter &p, const QRectF &r, const sn_raster_in *in, const Tema &t, const QColor &dom)
{
	if (in->vis == SN_V_NADA || !in->niveles || r.width() < 8 || r.height() < 4)
		return;
	const double gap = r.width() > 120 ? 2.0 : 1.5;
	int n = (int)std::floor(r.width() / 7.0);
	n = std::max(6, std::min(SN_VIS_BANDAS, n));
	auto nivel = [&](const float *v, int i) {
		/* las bandas se reparten: con menos barras se coge la media */
		int a = i * SN_VIS_BANDAS / n, b = std::max(a + 1, (i + 1) * SN_VIS_BANDAS / n);
		double s = 0;
		for (int k = a; k < b; k++)
			s += v[k];
		return std::clamp(s / (b - a) / 100.0, 0.0, 1.0);
	};
	const bool brillo = (in->flags & SN_R_BRILLO) != 0;
	p.save();
	p.setRenderHint(QPainter::Antialiasing, true);
	if (in->vis == SN_V_ONDA) {
		QPainterPath a, b;
		for (int i = 0; i < n; i++) {
			double x = r.left() + r.width() * i / (n - 1);
			double v = nivel(in->niveles, i);
			double s = (i % 2 ? 1 : -1) * v * r.height() * 0.48;
			double ym = r.center().y();
			if (i == 0) {
				a.moveTo(x, ym + s);
				b.moveTo(x, ym - s * 0.6);
			} else {
				a.lineTo(x, ym + s);
				b.lineTo(x, ym - s * 0.6);
			}
		}
		QLinearGradient g(r.topLeft(), r.topRight());
		for (int k = 0; k <= 4; k++)
			g.setColorAt(k / 4.0, color_vis(in, t, dom, k / 4.0));
		if (brillo) {
			QPen halo(QBrush(g), 6.0);
			halo.setJoinStyle(Qt::RoundJoin);
			p.save();
			p.setOpacity(p.opacity() * 0.25);
			p.strokePath(a, halo);
			p.restore();
		}
		p.save();
		p.setOpacity(p.opacity() * 0.45);
		p.strokePath(b, QPen(QBrush(g), 1.6));
		p.restore();
		QPen pa(QBrush(g), 2.4);
		pa.setJoinStyle(Qt::RoundJoin);
		p.strokePath(a, pa);
		p.restore();
		return;
	}
	const double bw = (r.width() - gap * (n - 1)) / n;
	for (int i = 0; i < n; i++) {
		double x = r.left() + i * (bw + gap);
		double v = nivel(in->niveles, i);
		QColor c = color_vis(in, t, dom, n > 1 ? (double)i / (n - 1) : 0);
		if (in->vis == SN_V_PUNTOS) {
			double d = std::min(bw, 6.0);
			double y = r.bottom() - d - v * (r.height() - d);
			if (brillo) {
				QColor h = c;
				h.setAlphaF(0.3);
				p.setPen(Qt::NoPen);
				p.setBrush(h);
				p.drawEllipse(QRectF(x + bw / 2 - d, y - d / 2, d * 2, d * 2));
			}
			p.setPen(Qt::NoPen);
			p.setBrush(c);
			p.drawEllipse(QRectF(x + bw / 2 - d / 2, y, d, d));
			continue;
		}
		double h = std::max(in->vis == SN_V_ESPEJO ? 0.08 : 0.06, v) * r.height();
		QRectF br = in->vis == SN_V_ESPEJO ? QRectF(x, r.center().y() - h / 2, bw, h) : QRectF(x, r.bottom() - h, bw, h);
		if (brillo) {
			QColor g = c;
			g.setAlphaF(0.28);
			p.setPen(Qt::NoPen);
			p.setBrush(g);
			p.drawRoundedRect(br.adjusted(-1.5, -1.5, 1.5, 1.5), 2.5, 2.5);
		}
		p.setPen(Qt::NoPen);
		p.setBrush(c);
		p.drawRoundedRect(br, std::min(1.5, bw / 3), std::min(1.5, bw / 3));
		if (in->vis == SN_V_BARRAS && in->picos) {
			double pk = nivel(in->picos, i);
			double y = r.bottom() - std::max(pk, 0.06) * r.height() - 3.0;
			if (y >= r.top() - 1) {
				QColor cc = c;
				cc.setAlphaF(0.9);
				p.fillRect(QRectF(x, y, bw, 2.0), cc);
			}
		}
	}
	p.restore();
}

/* ---------------- piezas ---------------- */

void caja(QPainter &p, const QRectF &r, double radio, const QColor &fondo)
{
	p.setPen(Qt::NoPen);
	p.setBrush(fondo);
	p.drawRoundedRect(r, radio, radio);
}

void franja(QPainter &p, const QRectF &r, const Tema &t)
{
	p.fillRect(QRectF(r.left(), r.top(), 4, r.height() / 2), t.acento2);
	p.fillRect(QRectF(r.left(), r.top() + r.height() / 2, 4, r.height() - r.height() / 2), t.acento);
}

void dibujar_portada(QPainter &p, const QRectF &r, double radio, bool hay, const QImage &img, const Tema &t, bool circulo = false)
{
	p.save();
	QPainterPath clip;
	if (circulo)
		clip.addEllipse(r);
	else
		clip.addRoundedRect(r, radio, radio);
	p.setClipPath(clip);
	if (hay && !img.isNull()) {
		/* llenar el cuadro sin deformar (recorte centrado) */
		double s = std::max(r.width() / img.width(), r.height() / img.height());
		QSizeF sz(img.width() * s, img.height() * s);
		QRectF dst(r.center().x() - sz.width() / 2, r.center().y() - sz.height() / 2, sz.width(), sz.height());
		p.drawImage(dst, img);
	} else {
		QLinearGradient g(r.topLeft(), r.bottomRight());
		g.setColorAt(0, t.acento2);
		g.setColorAt(1, t.acento);
		p.fillRect(r, g);
		/* nota musical sencilla */
		p.setRenderHint(QPainter::Antialiasing);
		p.setPen(Qt::NoPen);
		p.setBrush(QColor(255, 255, 255, 220));
		double u = r.width() / 10.0;
		p.drawEllipse(QRectF(r.left() + 3 * u, r.top() + 6 * u, 2.4 * u, 1.9 * u));
		p.drawRect(QRectF(r.left() + 4.8 * u, r.top() + 2.4 * u, 0.6 * u, 4.6 * u));
		p.drawRect(QRectF(r.left() + 4.8 * u, r.top() + 2.4 * u, 2.4 * u, 0.7 * u));
	}
	p.restore();
}

void progreso(QPainter &p, const QRectF &r, float frac, const QColor &fondo, const QColor &c, double radio = 1.5)
{
	p.setPen(Qt::NoPen);
	p.setBrush(fondo);
	p.drawRoundedRect(r, radio, radio);
	if (frac > 0) {
		p.setBrush(c);
		p.drawRoundedRect(QRectF(r.left(), r.top(), r.width() * std::clamp(frac, 0.0f, 1.0f), r.height()), radio, radio);
	}
}

struct Datos {
	const sn_raster_in *in;
	Tema t;
	QColor dom;
	bool hay_img;
	QImage img;
	QString titulo, artista, album, app;
	bool con_portada, con_barra, con_app, con_album, pausa;
	QColor pista; /* fondo de la barra de progreso */
};

/* ---------------- diseños ---------------- */

void d_barra(QPainter &p, const Datos &d, double W, double H)
{
	caja(p, QRectF(0, 0, W, H), 6, d.t.fondo);
	double x = 4;
	if (d.con_portada) {
		dibujar_portada(p, QRectF(4, 0, H, H), 0, d.hay_img, d.img, d.t);
		x = H + 4;
	}
	double vis_w = d.in->vis ? 92 : 0;
	double tx = x + 16, tw = W - tx - 14 - (vis_w ? vis_w + 12 : 0);
	texto(p, QRectF(tx, 14, tw, 30), letra_titulo(d.in->letra, 22), d.t.tinta, d.titulo);
	QString l2 = d.artista;
	if (d.con_app && !d.app.isEmpty())
		l2 += QStringLiteral(" · ") + d.app;
	texto(p, QRectF(tx, 45, tw, 22), letra_texto(d.in->letra, 15), d.t.sub, l2);
	if (vis_w)
		visualizador(p, QRectF(W - 14 - vis_w, 22, vis_w, H - 40), d.in, d.t, d.dom);
	if (d.con_barra && d.in->progreso >= 0)
		progreso(p, QRectF(x, H - 4, W - x, 4), d.in->progreso, d.pista, d.t.acento, 0);
	franja(p, QRectF(0, 0, W, H), d.t);
}

void d_tarjeta(QPainter &p, const Datos &d, double W, double H)
{
	caja(p, QRectF(0, 0, W, H), 10, d.t.fondo);
	const double m = 16;
	double x = m + 4;
	if (d.con_portada) {
		dibujar_portada(p, QRectF(x, m, 104, 104), 7, d.hay_img, d.img, d.t);
		x += 104 + 16;
	}
	double tw = W - x - m;
	double y = m + 2;
	if (d.con_app && !d.app.isEmpty()) {
		QFont f = letra_texto(d.in->letra, 12, true);
		f.setLetterSpacing(QFont::PercentageSpacing, 104);
		texto(p, QRectF(x, y, tw, 18), f, d.t.acento, QString::fromUtf8(d.in->rot_sonando ? d.in->rot_sonando : "Sonando en %1").arg(d.app));
		y += 22;
	}
	texto(p, QRectF(x, y, tw, 32), letra_titulo(d.in->letra, 25), d.t.tinta, d.titulo);
	y += 34;
	texto(p, QRectF(x, y, tw, 22), letra_texto(d.in->letra, 16), d.t.sub, d.artista);
	y += 22;
	if (d.con_album)
		texto(p, QRectF(x, y, tw, 20), letra_texto(d.in->letra, 13), d.t.sub, d.album);
	double vy = m + 104 + 10;
	if (d.in->vis)
		visualizador(p, QRectF(m + 4, vy, W - 2 * m - 4, 40), d.in, d.t, d.dom);
	if (d.con_barra && d.in->progreso >= 0) {
		double by = H - m - 10;
		QFont ft = letra_texto(d.in->letra, 12);
		QString a = q(d.in->t_ahora), b = q(d.in->t_total);
		texto(p, QRectF(m + 4, by - 8, 40, 18), ft, d.t.sub, a);
		texto(p, QRectF(W - m - 40, by - 8, 40, 18), ft, d.t.sub, b, Qt::AlignRight | Qt::AlignVCenter);
		progreso(p, QRectF(m + 48, by - 1, W - 2 * m - 96, 4), d.in->progreso, d.pista, d.t.acento, 2);
	}
	franja(p, QRectF(0, 0, W, H), d.t);
}

void d_vinilo(QPainter &p, const Datos &d, double W, double H)
{
	caja(p, QRectF(0, 0, W, H), 10, d.t.fondo);
	const double D = H - 24;
	QRectF disco(14, 12, D, D);
	p.save();
	p.setRenderHint(QPainter::Antialiasing);
	/* sombra */
	p.setPen(Qt::NoPen);
	p.setBrush(QColor(0, 0, 0, 120));
	p.drawEllipse(disco.translated(0, 2));
	p.translate(disco.center());
	p.rotate(d.in->giro);
	p.translate(-disco.center());
	/* surcos */
	QRadialGradient sur(disco.center(), D / 2);
	for (int k = 0; k <= 40; k++)
		sur.setColorAt(k / 40.0, k % 2 ? QColor(13, 13, 15) : QColor(29, 30, 34));
	p.setBrush(sur);
	p.drawEllipse(disco);
	/* brillo que gira con el disco */
	QConicalGradient bri(disco.center(), 20);
	bri.setColorAt(0.0, QColor(255, 255, 255, 0));
	bri.setColorAt(0.08, QColor(255, 255, 255, 38));
	bri.setColorAt(0.18, QColor(255, 255, 255, 0));
	bri.setColorAt(0.5, QColor(255, 255, 255, 0));
	bri.setColorAt(0.58, QColor(255, 255, 255, 28));
	bri.setColorAt(0.68, QColor(255, 255, 255, 0));
	bri.setColorAt(1.0, QColor(255, 255, 255, 0));
	p.setBrush(bri);
	p.drawEllipse(disco);
	/* etiqueta: la portada */
	double e = D * 0.42;
	QRectF et(disco.center().x() - e / 2, disco.center().y() - e / 2, e, e);
	if (d.con_portada)
		dibujar_portada(p, et, 0, d.hay_img, d.img, d.t, true);
	else {
		p.setBrush(d.t.acento);
		p.drawEllipse(et);
	}
	p.setBrush(QColor(11, 15, 20));
	p.drawEllipse(QRectF(disco.center().x() - 3, disco.center().y() - 3, 6, 6));
	p.restore();
	/* brazo: sube en pausa */
	p.save();
	p.setRenderHint(QPainter::Antialiasing);
	QPointF eje(disco.right() - 4, disco.top() + 6);
	p.translate(eje);
	p.rotate(d.pausa ? -4 : 24);
	QLinearGradient met(QPointF(-3, 0), QPointF(3, 0));
	met.setColorAt(0, QColor(0xaa, 0xb4, 0xbf));
	met.setColorAt(1, QColor(0xe3, 0xe8, 0xee));
	p.setPen(Qt::NoPen);
	p.setBrush(met);
	p.drawRoundedRect(QRectF(-3, 0, 6, D * 0.62), 3, 3);
	p.setBrush(QColor(0xc9, 0xd1, 0xda));
	p.drawRoundedRect(QRectF(-5, D * 0.62 - 4, 10, 13), 2, 2);
	p.setBrush(QColor(0x8d, 0x98, 0xa5));
	p.drawEllipse(QRectF(-7, -7, 14, 14));
	p.restore();
	double x = 14 + D + 26, tw = W - x - 16;
	double y = 16;
	if (d.con_app && !d.app.isEmpty()) {
		texto(p, QRectF(x, y, tw, 18), letra_texto(d.in->letra, 12, true), d.t.acento, QString::fromUtf8(d.in->rot_sonando ? d.in->rot_sonando : "Sonando en %1").arg(d.app));
		y += 20;
	}
	texto(p, QRectF(x, y, tw, 30), letra_titulo(d.in->letra, 22), d.t.tinta, d.titulo);
	y += 30;
	texto(p, QRectF(x, y, tw, 20), letra_texto(d.in->letra, 15), d.t.sub, d.artista);
	y += 24;
	if (d.in->vis)
		visualizador(p, QRectF(x, y, tw, H - y - 22), d.in, d.t, d.dom);
	if (d.con_barra && d.in->progreso >= 0)
		progreso(p, QRectF(x, H - 16, tw, 3), d.in->progreso, d.pista, d.t.acento, 1.5);
	franja(p, QRectF(0, 0, W, H), d.t);
}

void d_mini(QPainter &p, const Datos &d, double W, double H)
{
	p.setRenderHint(QPainter::Antialiasing);
	caja(p, QRectF(0, 0, W, H), H / 2, d.t.fondo);
	double x = 8;
	if (d.con_portada) {
		dibujar_portada(p, QRectF(7, 7, H - 14, H - 14), 0, d.hay_img, d.img, d.t, true);
		x = H + 2;
	}
	if (d.in->vis) {
		visualizador(p, QRectF(x, 14, 34, H - 28), d.in, d.t, d.dom);
		x += 44;
	}
	QString s = d.artista.isEmpty() ? d.titulo : d.artista + QStringLiteral(" — ") + d.titulo;
	texto(p, QRectF(x, 0, W - x - 18, H), letra_titulo(d.in->letra, 17), d.t.tinta, s);
	if (d.con_barra && d.in->progreso >= 0) {
		p.save();
		QPainterPath clip;
		clip.addRoundedRect(QRectF(0, 0, W, H), H / 2, H / 2);
		p.setClipPath(clip);
		progreso(p, QRectF(0, H - 3, W, 3), d.in->progreso, QColor(0, 0, 0, 0), d.t.acento, 0);
		p.restore();
	}
}

void d_vertical(QPainter &p, const Datos &d, double W, double H)
{
	caja(p, QRectF(0, 0, W, H), 8, d.t.fondo);
	double y = 0;
	if (d.con_portada) {
		p.save();
		QPainterPath clip;
		clip.addRoundedRect(QRectF(0, 0, W, H), 8, 8);
		p.setClipPath(clip);
		dibujar_portada(p, QRectF(0, 0, W, W), 0, d.hay_img, d.img, d.t);
		p.restore();
		y = W;
	}
	const double m = 16;
	y += 12;
	/* titulo en dos lineas como mucho */
	QFont ft = letra_titulo(d.in->letra, 21);
	p.setFont(ft);
	p.setPen(d.t.tinta);
	QFontMetricsF fm(ft);
	QRectF tr(m, y, W - 2 * m, fm.lineSpacing() * 2 + 2);
	QString t = d.titulo;
	if (fm.horizontalAdvance(t) > tr.width() * 2 - 10)
		t = fm.elidedText(t, Qt::ElideRight, tr.width() * 2 - 10);
	QRectF usado = p.boundingRect(tr, Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, t);
	p.drawText(tr, Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, t);
	y += std::min(usado.height(), tr.height()) + 4;
	texto(p, QRectF(m, y, W - 2 * m, 20), letra_texto(d.in->letra, 15), d.t.sub, d.artista);
	y += 22;
	if (d.con_app && !d.app.isEmpty()) {
		texto(p, QRectF(m, y, W - 2 * m, 18), letra_texto(d.in->letra, 12, true), d.t.acento, d.app);
		y += 20;
	}
	double fin = H - m - (d.con_barra ? 10 : 0);
	if (d.in->vis && fin - y > 12)
		visualizador(p, QRectF(m, y + 4, W - 2 * m, std::min(44.0, fin - y - 6)), d.in, d.t, d.dom);
	if (d.con_barra && d.in->progreso >= 0)
		progreso(p, QRectF(m, H - m - 3, W - 2 * m, 3), d.in->progreso, d.pista, d.t.acento, 1.5);
	franja(p, QRectF(0, 0, W, H), d.t);
}

void d_holo(QPainter &p, const Datos &d, double W, double H)
{
	Tema h = d.t;
	h.tinta = QColor(0xd6, 0xec, 0xff);
	h.sub = QColor(0xa9, 0xd4, 0xff);
	h.acento = QColor(0x7f, 0xc4, 0xff);
	const QColor borde(120, 190, 255, 180);
	p.setRenderHint(QPainter::Antialiasing);
	/* resplandor exterior */
	for (int k = 4; k >= 1; k--) {
		QPen pen(QColor(62, 143, 214, 22 * (5 - k)), k * 3.0);
		p.setPen(pen);
		p.setBrush(Qt::NoBrush);
		p.drawRoundedRect(QRectF(4, 4, W - 8, H - 8), 4, 4);
	}
	p.setPen(Qt::NoPen);
	p.setBrush(QColor(62, 143, 214, 26));
	p.drawRoundedRect(QRectF(4, 4, W - 8, H - 8), 4, 4);
	/* lineas de barrido */
	for (double y = 6; y < H - 6; y += 4)
		p.fillRect(QRectF(5, y, W - 10, 1.5), QColor(62, 143, 214, 22));
	p.setPen(QPen(borde, 1.2));
	p.setBrush(Qt::NoBrush);
	p.drawRoundedRect(QRectF(4, 4, W - 8, H - 8), 4, 4);
	double x = 18;
	if (d.con_portada) {
		QRectF pr(16, 16, H - 32, H - 32);
		p.save();
		p.setOpacity(p.opacity() * 0.85);
		QImage img = d.img;
		if (d.hay_img && !img.isNull()) {
			/* portada azulada, como un holograma */
			QImage g = img.convertToFormat(QImage::Format_Grayscale8).convertToFormat(QImage::Format_ARGB32_Premultiplied);
			QPainter pp(&g);
			pp.setCompositionMode(QPainter::CompositionMode_Multiply);
			pp.fillRect(g.rect(), QColor(120, 196, 255));
			pp.end();
			img = g;
		}
		dibujar_portada(p, pr, 2, d.hay_img, img, h);
		p.restore();
		p.setPen(QPen(borde, 1));
		p.setBrush(Qt::NoBrush);
		p.drawRect(pr);
		x = pr.right() + 16;
	}
	double tw = W - x - 20;
	QFont fs = letra_texto(d.in->letra, 11, true);
	fs.setLetterSpacing(QFont::PercentageSpacing, 118);
	QString cab = QString::fromUtf8(d.in->rot_ahora ? d.in->rot_ahora : "AHORA SUENA");
	if (d.con_app && !d.app.isEmpty())
		cab += QStringLiteral(" · ") + d.app.toUpper();
	texto(p, QRectF(x, 16, tw, 16), fs, h.acento, cab);
	/* titulo con brillo */
	QFont ft = letra_titulo(d.in->letra, 23);
	QRectF trr(x, 34, tw, 32);
	p.save();
	QColor gl(62, 143, 214, 110);
	for (int k = 0; k < 4; k++) {
		static const double dx[4] = {-1.2, 1.2, 0, 0}, dy[4] = {0, 0, -1.2, 1.2};
		texto(p, trr.translated(dx[k], dy[k]), ft, gl, d.titulo);
	}
	p.restore();
	texto(p, trr, ft, h.tinta, d.titulo);
	texto(p, QRectF(x, 66, tw, 20), letra_texto(d.in->letra, 15), h.sub, d.artista);
	if (d.in->vis)
		visualizador(p, QRectF(x, 88, tw, H - 88 - (d.con_barra ? 22 : 16)), d.in, h, d.dom);
	if (d.con_barra && d.in->progreso >= 0)
		progreso(p, QRectF(x, H - 18, tw, 2), d.in->progreso, QColor(120, 190, 255, 50), h.acento, 0);
}

void d_texto(QPainter &p, const Datos &d, double W, double H)
{
	QString s = d.artista.isEmpty() ? d.titulo : d.artista + QStringLiteral(" — ") + d.titulo;
	if (d.con_app && !d.app.isEmpty())
		s += QStringLiteral("  (") + d.app + QStringLiteral(")");
	QFont f = letra_titulo(d.in->letra, 30);
	QFontMetricsF fm(f);
	QRectF r(6, 4, W - 12, 44);
	QString e = fm.elidedText(s, Qt::ElideRight, r.width());
	QColor tinta = d.in->tema == SN_T_CLARO ? QColor(Qt::white) : d.t.tinta;
	p.setRenderHint(QPainter::Antialiasing);
	/* el texto con contorno es caro (~6 ms): se dibuja una vez por cancion y
	 * se reutiliza en cada fotograma */
	{
		static std::mutex m;
		static QString clave;
		static QImage capa;
		const qreal dpr = p.transform().m11();
		QString k = e + QLatin1Char('|') + f.toString() + QLatin1Char('|') + QString::number(tinta.rgba()) +
			    QLatin1Char('|') + QString::number(dpr) + QLatin1Char('|') + QString::number(r.width());
		std::lock_guard<std::mutex> l(m);
		if (k != clave) {
			QImage c(QSize((int)std::ceil((r.width() + 12) * dpr), (int)std::ceil((r.height() + 12) * dpr)),
				 QImage::Format_ARGB32_Premultiplied);
			c.fill(Qt::transparent);
			QPainter cp(&c);
			cp.setRenderHint(QPainter::Antialiasing);
			cp.scale(dpr, dpr);
			QPainterPath path;
			path.addText(QPointF(6, 6 + (r.height() + fm.capHeight()) / 2), f, e);
			cp.setPen(QPen(QColor(0, 0, 0, 200), 5.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
			cp.setBrush(Qt::NoBrush);
			cp.drawPath(path);
			cp.setPen(Qt::NoPen);
			cp.setBrush(tinta);
			cp.drawPath(path);
			cp.end();
			capa = c;
			clave = k;
		}
		p.drawImage(QRectF(r.left() - 6, r.top() - 6, r.width() + 12, r.height() + 12), capa);
	}
	double ancho_txt = std::min(r.width(), fm.horizontalAdvance(e));
	if (d.in->vis)
		visualizador(p, QRectF(r.left(), 54, std::max(220.0, std::min(ancho_txt, 360.0)), 34), d.in, d.t, d.dom);
	if (d.con_barra && d.in->progreso >= 0 && !d.in->vis)
		progreso(p, QRectF(r.left(), 56, std::max(220.0, std::min(ancho_txt, 360.0)), 4), d.in->progreso,
			 QColor(0, 0, 0, 120), d.t.acento, 2);
}

} // namespace

extern "C" SN_UI_API void sn_raster_medida(int abi, int diseno, float escala, int *ancho, int *alto)
{
	(void)abi;
	if (diseno < 0 || diseno >= SN_D_N)
		diseno = SN_D_TARJETA;
	if (!(escala > 0.2f && escala < 6.0f))
		escala = 1.0f;
	if (ancho)
		*ancho = std::max(1, (int)std::lround(BASE[diseno].w * escala));
	if (alto)
		*alto = std::max(1, (int)std::lround(BASE[diseno].h * escala));
}

extern "C" SN_UI_API int sn_raster_tarjeta(int abi, const struct sn_raster_in *in, struct sn_raster_out *out)
{
	/* sin QGuiApplication (OBS sin interfaz, pruebas) Qt no puede dibujar letras */
	if (!QGuiApplication::instance())
		return 0;
	if (abi != SN_RASTER_ABI || !in || !out)
		return 0;
	memset(out, 0, sizeof(*out));
	int di = (in->diseno >= 0 && in->diseno < SN_D_N) ? in->diseno : SN_D_TARJETA;
	float esc = (in->escala > 0.2f && in->escala < 6.0f) ? in->escala : 1.0f;
	int W = 0, H = 0;
	sn_raster_medida(abi, di, esc, &W, &H);
	QImage img(W, H, QImage::Format_ARGB32_Premultiplied);
	img.fill(Qt::transparent);
	if (in->aparicion > 0.001f) {
		Datos d{};
		d.in = in;
		d.hay_img = (in->flags & SN_R_PORTADA) && portada(in, &d.img, &d.dom);
		if (!d.hay_img)
			d.dom = QColor(0x3e, 0x8f, 0xd6);
		d.t = tema(in, d.dom);
		d.titulo = q(in->titulo);
		d.artista = q(in->artista);
		d.album = q(in->album);
		d.app = q(in->app);
		d.con_portada = (in->flags & SN_R_PORTADA) != 0;
		d.con_barra = (in->flags & SN_R_BARRA) != 0;
		d.con_app = (in->flags & SN_R_APP) != 0;
		d.con_album = (in->flags & SN_R_ALBUM) != 0;
		d.pausa = (in->flags & SN_R_PAUSA) != 0;
		d.pista = in->tema == SN_T_CLARO ? QColor(0, 0, 0, 30) : QColor(255, 255, 255, 36);
		QPainter p(&img);
		p.setRenderHint(QPainter::Antialiasing, true);
		p.setRenderHint(QPainter::TextAntialiasing, true);
		p.setRenderHint(QPainter::SmoothPixmapTransform, true);
		/* entrada/salida: suavizado, y deslizar desde abajo si toca */
		double a = std::clamp((double)in->aparicion, 0.0, 1.0);
		double e = 1 - (1 - a) * (1 - a) * (1 - a);
		p.setOpacity(in->animacion == 2 ? 1.0 : e);
		p.scale(esc, esc);
		if (in->animacion == 0)
			p.translate(0, (1 - e) * 14);
		double bw = BASE[di].w, bh = BASE[di].h;
		switch (di) {
		case SN_D_BARRA:
			d_barra(p, d, bw, bh);
			break;
		case SN_D_VINILO:
			d_vinilo(p, d, bw, bh);
			break;
		case SN_D_MINI:
			d_mini(p, d, bw, bh);
			break;
		case SN_D_VERTICAL:
			d_vertical(p, d, bw, bh);
			break;
		case SN_D_HOLO:
			d_holo(p, d, bw, bh);
			break;
		case SN_D_TEXTO:
			d_texto(p, d, bw, bh);
			break;
		default:
			d_tarjeta(p, d, bw, bh);
			break;
		}
		p.end();
	}
	QImage o = img.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
	size_t bytes = (size_t)o.bytesPerLine() * (size_t)o.height();
	out->rgba = (uint8_t *)malloc(bytes);
	if (!out->rgba)
		return 0;
	memcpy(out->rgba, o.constBits(), bytes);
	out->ancho = o.width();
	out->alto = o.height();
	out->paso = (int)o.bytesPerLine();
	return 1;
}

extern "C" SN_UI_API void sn_raster_liberar(struct sn_raster_out *out)
{
	if (!out)
		return;
	free(out->rgba);
	out->rgba = nullptr;
}

extern "C" SN_UI_API int sn_raster_letras(int abi, const char *dir)
{
	if (!QGuiApplication::instance())
		return 0;
	if (abi != SN_RASTER_ABI || !dir)
		return 0;
	QDir d(QString::fromUtf8(dir));
	int n = 0;
	const QStringList fs = d.entryList({QStringLiteral("*.ttf"), QStringLiteral("*.otf")}, QDir::Files);
	for (const QString &f : fs)
		if (QFontDatabase::addApplicationFont(d.absoluteFilePath(f)) >= 0)
			n++;
	return n;
}
