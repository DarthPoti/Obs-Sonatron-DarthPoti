/* Sonatron by DarthPoti - version (la compilacion puede fijarla con -D)
 * Copyright (C) 2026 DarthPoti
 * SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#ifndef SONATRON_VERSION
#define SONATRON_VERSION "1.0.0-beta.1"
#endif
#define SONATRON_REPO "DarthPoti/Obs-Sonatron-DarthPoti"
#define SN_VERSION SONATRON_VERSION
#define SN_WIDEN2(x) L##x
#define SN_WIDEN(x) SN_WIDEN2(x)
#define SN_USER_AGENT "Sonatron/" SN_VERSION " (OBS plugin by DarthPoti)"
#define SN_USER_AGENT_W L"Sonatron/" SN_WIDEN(SN_VERSION) L" (OBS plugin by DarthPoti)"
