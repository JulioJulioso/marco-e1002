# Marco: fotos, tablero, cumpleaños y partido

Guía corta para usar el reTerminal E1002 con esta capa `marco`.

## Fotos

1. Inserta una micro SD FAT32 (hasta 32 GB) y reinicia el marco. Si la tarjeta está vacía, el firmware crea `images/horizontal`, `images/vertical` y `marco.json`, y deja una foto de muestra en cada carpeta.
2. Para cargar muchas fotos: `python tools/prep_sd.py --src CARPETA --dest sd_staging`. El script aplica el EXIF, deja JPEG baseline de 1600 px y separa horizontales de verticales. Copia el contenido de `sd_staging` a la raíz de la tarjeta.
3. También puedes subir desde la web de PhotoFrame. El marco rota los álbumes (PNG / EPDGZ / JPEG) junto con las carpetas `images/horizontal` e `images/vertical`.
4. El marco recorta y ditheriza al mostrar. No hace falta convertir a 6 colores antes. Un JPEG de más de 2 MB no entra al ciclo: pásalo por `prep_sd.py`.

Con la micro SD puesta, el marco lee la tarjeta. Los álbumes que estaban en la memoria interna siguen ahí, pero no se copian solos.

De día muestra una foto horizontal. Entre `dash_start` y `dash_end` (por defecto 21:30–23:00) muestra el tablero. El botón derecho fuerza el tablero.

## Cumpleaños

1. Despierta el marco (botón verde).
2. Abre `http://<ip-del-marco>/cumpleanos` (también hay un enlace en la web de `/`).
3. Escribe Nombre, Día y Mes. Pulsa **Agregar**.
4. Hace falta almacenamiento: micro SD o la memoria interna del marco. Si no hay, la página avisa y no guarda.
5. Pulsa **Ver tablero ahora** para redibujar.

El tablero muestra el próximo cumpleaños, aunque sea el mes o el año siguiente. Si hay varios el mismo día, salen juntos. Si no hay ninguno, muestra `-`.

Los datos quedan en `/cumpleanos.json` de la SD.

## Partido de Universidad de Chile

El marco descarga `data/udechile.json` desde GitHub.

El JSON en `main` es el que descarga el marco. Si GitHub tiene un archivo de más de 14 días, el tablero muestra **Sin datos del partido**.

La Action **Partido de la U** corre cada día. El log del 24 de diciembre muestra `APISPORTS_KEY` vacío y el script antiguo terminaba bien sin reescribir el archivo. Si el secret falta, la Action ahora falla en vez de dejar el JSON viejo.

Para armar el JSON a mano, con la clave en el entorno:

```bash
python tools/udechile.py --out data/udechile.json
```

Si el JSON tiene más de 14 días, el tablero dice **Sin datos del partido**. No inventa un partido viejo.

Hoy 24 de diciembre de 2026 no hay próximo partido publicado: el tablero dice **Sin partido**. El último fue la final de Copa Chile. El marcador compacto es `U 1(3) - 1(2)`; con la fuente de 34 px el nombre Colo-Colo no cabe en la columna, así que el tablero muestra **CC**. Debajo va **Copa Chile Campeón**. Si el nombre cabe, se deja completo (Universidad Católica como rival del próximo partido). Si no cabe, se usa el diminutivo de la tabla (Colo-Colo → CC, Universidad Católica → UC).

## Plantilla digital

```bash
python tools/dashboard.py --photo data/sample_vertical.jpg --out tools/dashboard_preview.png --mode both
```

Salen `*_layout.png` (tintas teóricas) y `*_device.png` (paleta medida, más parecida al e-paper).

Iconos del clima: Meteocons (MIT), en `tools/assets/weather/`. Torta de cumpleaños: OpenMoji 1F382 (CC BY-SA 4.0), en `tools/assets/cake/`. Ambos van cuantizados a las 6 tintas Spectra.

Comparar con una foto del panel:

```bash
python tools/dashboard.py --photo data/sample_vertical.jpg --out tools/dashboard_preview.png --compare foto_del_panel.jpg
```

Misma foto en horizontal y vertical:

```bash
python tools/compare_photos.py --photo data/sample_horizontal.jpg --out tools/photo_compare
```
