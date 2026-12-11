# PlutoBook packages

[PlutoBook](https://github.com/plutoprint/plutobook) (MPL 2.0) lays out HTML and CSS and draws it with Cairo, without a browser engine and without JavaScript. Paperboy uses it for the
preview of a web publication; the mail client Origami shows HTML mail with it. HaikuPorts has no recipe, so it is built here:

    ./package.sh

makes `plutobook` and `plutobook_devel` in `/Develop/scratch/plutobook-pkg` (`WORK=` for another folder, `REVISION=` for the package revision). It needs the development packages
of cairo, fontconfig, expat, freetype, harfbuzz, icu74, curl, libjpeg_turbo and libwebp. The upstream project builds with meson; the `Makefile` here has the same sources and flags, so
that no further build tool is needed.
