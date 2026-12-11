/* Sonatron by DarthPoti - el plan B de ventanas solo existe en Windows
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "lector.h"

bool sn_ventanas_iniciar(const char *patrones_extra)
{
	(void)patrones_extra;
	return false;
}

void sn_ventanas_parar(void)
{
}

bool sn_ventanas_orden(const char *id, int orden, int64_t arg)
{
	(void)id;
	(void)orden;
	(void)arg;
	return false;
}
