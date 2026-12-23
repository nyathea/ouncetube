#!/bin/sh
# Builds Mesa's software OpenGL ES from the OunceVK sources, for the test bed.
cd "$(dirname "$0")/.." && mkdir -p build/mesa
docker run --rm --network none -v "$(cd "${OUNCEVK:-deps/ouncevk}" && pwd):/src:ro" -v "$PWD/build/mesa:/out" ouncevk:latest sh -c '
cd /tmp && PYTHONDONTWRITEBYTECODE=1 meson setup /tmp/b /src --prefix=/out --libdir=lib --wrap-mode=nodownload -Dbuildtype=release \
 -Dplatforms= -Dgallium-drivers=llvmpipe -Dvulkan-drivers= -Dglx=disabled -Dgbm=disabled -Degl=enabled -Dgles1=disabled \
 -Dgles2=enabled -Dopengl=true -Dglvnd=disabled -Dllvm=enabled -Dshared-llvm=enabled -Dvideo-codecs= -Dxmlconfig=disabled -Dexpat=disabled -Dzlib=disabled -Dzstd=disabled -Dshader-cache=disabled -Dvalgrind=disabled -Dlibunwind=disabled \
 && ninja -C /tmp/b -j7 install'
