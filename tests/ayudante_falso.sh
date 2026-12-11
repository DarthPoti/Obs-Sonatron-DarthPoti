#!/bin/sh
# Sonatron by DarthPoti - ayudante falso de Mac para probar el cliente en Linux
# ayudante falso: imita las lineas de sonatron-mr
echo '{"t":"listo","info":"falso"}'
echo '{"t":"pista","id":"com.spotify.client","app":"Spotify","titulo":"Despechá","artista":"Rosalía","album":"Motomami","estado":1,"pos":1000,"dur":157000,"portada":"iVBORw0KGgo=","mime":"image/png"}'
sleep 2
echo '{"t":"pista","id":"com.apple.Music","app":"Música","titulo":"Bohemian Rhapsody","artista":"Queen","estado":1,"pos":0,"dur":354000,"sin_portada":1}'
while read l; do
  echo "{\"t\":\"error\",\"msg\":\"orden $l\"}"
  if [ "$l" = "toggle" ]; then echo '{"t":"pista","id":"com.apple.Music","app":"Música","titulo":"Bohemian Rhapsody","artista":"Queen","estado":2,"pos":3000,"dur":354000}'; fi
done
