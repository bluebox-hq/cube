#!/usr/bin/env sh
# Run from firmware/ before the first `idf.py build` of a clean checkout.
#
# idf-component-manager 2.2 evaluates `$CONFIG{...}` conditions from the
# manifests it inspects while solving (LVGL 9.6 has them) and aborts with
# `MissingKconfigError: LV_USE_FREETYPE` when build/config/sdkconfig.json does
# not exist yet, which is always the case on a clean build. Seeding the file
# with the values the conditions need lets the solver finish; the build then
# regenerates the file from Kconfig.
set -eu
mkdir -p build/config
if [ ! -f build/config/sdkconfig.json ]; then
  printf '{"LV_USE_FREETYPE":false,"LV_USE_LIBJPEG_TURBO":false,"LV_USE_LIBPNG":false,"LV_USE_LZ4":false,"LV_USE_LZ4_INTERNAL":false}\n' \
    > build/config/sdkconfig.json
fi
