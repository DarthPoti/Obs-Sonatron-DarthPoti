# Sonatron by DarthPoti - lanzador del ayudante de macOS
# Copyright (C) 2026 DarthPoti
# SPDX-License-Identifier: GPL-3.0-or-later
#
# /usr/bin/perl es un programa del sistema con permiso para leer «Now
# Playing» en macOS 15.4+. Este archivo solo carga sonatron-mr.dylib dentro
# de perl y llama a su funcion principal, que hace todo el trabajo.
# uso: /usr/bin/perl sonatron-mr.pl /ruta/sonatron-mr.dylib
use strict;
use warnings;
use DynaLoader;

my $ruta = shift @ARGV or die "falta la ruta de sonatron-mr.dylib\n";
my $lib = DynaLoader::dl_load_file($ruta, 0)
  or do { print "{\"t\":\"error\",\"msg\":\"no carga el ayudante\"}\n"; exit 1; };
my $f = DynaLoader::dl_find_symbol($lib, "sonatron_mr_principal")
  or do { print "{\"t\":\"error\",\"msg\":\"ayudante sin funcion principal\"}\n"; exit 1; };
DynaLoader::dl_install_xsub("main::sonatron_principal", $f);
sonatron_principal();
