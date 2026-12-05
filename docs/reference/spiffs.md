# SPIFFS filesystem

AuraLink stores its web interface on a SPIFFS partition in flash. The standard
ESP32-S3 N16R8 partition table reserves a 3.875 MiB storage partition.

## Partition layout

| Partition | Address | Size |
| --- | ---: | ---: |
| NVS | `0x9000` | 64 KiB |
| Factory application | `0x20000` | 12 MiB |
| SPIFFS storage | `0xC20000` | 3.875 MiB |

The complete table is `components/boards/partitions-16m.csv`. SPIFFS is mounted
at `/spiffs` during startup.

## Web assets

The `data/www/` directory contains the browser interface:

- `index.html`: device dashboard and controls.
- `network.html`: Wi-Fi configuration.
- `logs.html`: live log viewer.
- `shell.js`, `app.css`, and `style.css`: shared navigation, status, and styling.

The build stages `data/` through `scripts/gen_spiffs_image.py`. HTML, CSS,
and JavaScript files are gzip-compressed to reduce flash use. Other files are
copied unchanged. The web server serves the compressed assets with the
appropriate `Content-Encoding: gzip` header.

Both ESP-IDF and PlatformIO use the same staging script. With ESP-IDF,
`idf.py flash` writes the application, partition table, and SPIFFS image.
With PlatformIO, upload the filesystem separately:

```bash
pio run -e esp32s3 -t upload
pio run -e esp32s3 -t uploadfs
```

## File management API

The web server exposes file-management endpoints for the mounted filesystem:

**Upload a file:**

```bash
curl -X POST "http://<device-ip>/api/fs/upload?path=/spiffs/www/index.html" \
     --data-binary @index.html
```

**Delete a file:**

```bash
curl -X POST "http://<device-ip>/api/fs/delete?path=/spiffs/www/old.html"
```

**List a directory:**

```bash
curl "http://<device-ip>/api/fs/list?dir=/spiffs/www"
```

Paths are restricted to `/spiffs/`; directory traversal is rejected.
