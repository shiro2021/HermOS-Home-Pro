#
# MuPDF for the PDF Cell: reading, searching, and marking PDF files. Scripts, forms' scripts, other
# formats, colour profiles, and network access are left out.
#
MUPDF_DIR := $(call select_from_ports,mupdf_hermos)/src/lib/mupdf

# MuPDF itself, with the 14 standard fonts
SRC_C += \
         generated/resources/fonts/urw/Dingbats.cff.c generated/resources/fonts/urw/NimbusBoxes-Regular.cff.c \
         generated/resources/fonts/urw/NimbusMonoPS-Bold.cff.c \
         generated/resources/fonts/urw/NimbusMonoPS-BoldItalic.cff.c \
         generated/resources/fonts/urw/NimbusMonoPS-Italic.cff.c \
         generated/resources/fonts/urw/NimbusMonoPS-Regular.cff.c \
         generated/resources/fonts/urw/NimbusRoman-Bold.cff.c \
         generated/resources/fonts/urw/NimbusRoman-BoldItalic.cff.c \
         generated/resources/fonts/urw/NimbusRoman-Italic.cff.c \
         generated/resources/fonts/urw/NimbusRoman-Regular.cff.c \
         generated/resources/fonts/urw/NimbusSans-Bold.cff.c \
         generated/resources/fonts/urw/NimbusSans-BoldItalic.cff.c \
         generated/resources/fonts/urw/NimbusSans-Italic.cff.c \
         generated/resources/fonts/urw/NimbusSans-Regular.cff.c \
         generated/resources/fonts/urw/StandardSymbolsPS.cff.c

# MuPDF itself, with the 14 standard fonts
SRC_C += \
         source/fitz/archive.c source/fitz/bbox-device.c source/fitz/bidi-std.c source/fitz/bidi.c \
         source/fitz/bitmap.c source/fitz/brotli.c source/fitz/buffer.c source/fitz/color-fast.c \
         source/fitz/color-icc-create.c source/fitz/color-lcms.c source/fitz/colorspace.c source/fitz/compress.c \
         source/fitz/compressed-buffer.c source/fitz/context.c source/fitz/crypt-aes.c source/fitz/crypt-arc4.c \
         source/fitz/crypt-md5.c source/fitz/crypt-sha2.c source/fitz/deskew.c source/fitz/device.c \
         source/fitz/directory.c source/fitz/document-all.c source/fitz/document.c source/fitz/draw-affine.c \
         source/fitz/draw-blend.c source/fitz/draw-device.c source/fitz/draw-edge.c source/fitz/draw-edgebuffer.c \
         source/fitz/draw-glyph.c source/fitz/draw-mesh.c source/fitz/draw-paint.c source/fitz/draw-path.c \
         source/fitz/draw-rasterize.c source/fitz/draw-scale-simple.c source/fitz/draw-unpack.c \
         source/fitz/encode-basic.c source/fitz/encode-fax.c source/fitz/encode-jpx.c source/fitz/encodings.c \
         source/fitz/error.c source/fitz/filter-basic.c source/fitz/filter-brotli.c source/fitz/filter-dct.c \
         source/fitz/filter-fax.c source/fitz/filter-flate.c source/fitz/filter-jbig2.c \
         source/fitz/filter-leech.c source/fitz/filter-lzw.c source/fitz/filter-predict.c \
         source/fitz/filter-sgi.c source/fitz/filter-thunder.c source/fitz/font.c source/fitz/ftoa.c \
         source/fitz/geometry.c source/fitz/getopt.c source/fitz/glyph.c source/fitz/glyphbox.c \
         source/fitz/gz-doc.c source/fitz/halftone.c source/fitz/harfbuzz.c source/fitz/hash.c source/fitz/heap.c \
         source/fitz/image.c source/fitz/jmemcust.c source/fitz/json.c source/fitz/leptonica-wrap.c \
         source/fitz/link.c source/fitz/list-device.c source/fitz/load-bmp.c source/fitz/load-gif.c \
         source/fitz/load-jbig2.c source/fitz/load-jpeg.c source/fitz/load-jpx.c source/fitz/load-jxr.c \
         source/fitz/load-png.c source/fitz/load-pnm.c source/fitz/load-psd.c source/fitz/load-tiff.c \
         source/fitz/log.c source/fitz/memento.c source/fitz/memory.c source/fitz/noto.c source/fitz/ocr-device.c \
         source/fitz/outline.c source/fitz/output-cbz.c source/fitz/output-csv.c source/fitz/output-docx.c \
         source/fitz/output-jpeg.c source/fitz/output-pcl.c source/fitz/output-pclm.c source/fitz/output-pdfocr.c \
         source/fitz/output-png.c source/fitz/output-pnm.c source/fitz/output-ps.c source/fitz/output-psd.c \
         source/fitz/output-pwg.c source/fitz/output-svg.c source/fitz/output.c source/fitz/path.c \
         source/fitz/pixmap.c source/fitz/pool.c source/fitz/printf.c source/fitz/random.c \
         source/fitz/separation.c source/fitz/shade.c source/fitz/skew.c source/fitz/stext-boxer.c \
         source/fitz/stext-device.c source/fitz/stext-output.c source/fitz/stext-para.c \
         source/fitz/stext-search.c source/fitz/stext-table.c source/fitz/store.c source/fitz/stream-open.c \
         source/fitz/stream-read.c source/fitz/string.c source/fitz/strtof.c source/fitz/subset-cff.c \
         source/fitz/subset-ttf.c source/fitz/svg-device.c source/fitz/test-device.c source/fitz/text-decoder.c \
         source/fitz/text.c source/fitz/time.c source/fitz/trace-device.c source/fitz/track-usage.c \
         source/fitz/transition.c source/fitz/tree.c source/fitz/ucdn.c source/fitz/uncfb.c \
         source/fitz/unlibarchive.c source/fitz/untar.c source/fitz/unzip.c source/fitz/util.c source/fitz/warp.c \
         source/fitz/writer.c source/fitz/xml-write.c source/fitz/xml.c source/fitz/xmltext-device.c \
         source/fitz/zip.c

# MuPDF itself, with the 14 standard fonts
SRC_C += \
         source/pdf/pdf-af.c source/pdf/pdf-annot.c source/pdf/pdf-appearance.c source/pdf/pdf-clean-file.c \
         source/pdf/pdf-clean.c source/pdf/pdf-cmap-load.c source/pdf/pdf-cmap-parse.c source/pdf/pdf-cmap.c \
         source/pdf/pdf-colorspace.c source/pdf/pdf-crypt.c source/pdf/pdf-device.c source/pdf/pdf-event.c \
         source/pdf/pdf-font-add.c source/pdf/pdf-font.c source/pdf/pdf-form.c source/pdf/pdf-function.c \
         source/pdf/pdf-graft.c source/pdf/pdf-image-rewriter.c source/pdf/pdf-image.c source/pdf/pdf-interpret.c \
         source/pdf/pdf-js.c source/pdf/pdf-label.c source/pdf/pdf-layer.c source/pdf/pdf-layout.c \
         source/pdf/pdf-lex.c source/pdf/pdf-link.c source/pdf/pdf-metrics.c source/pdf/pdf-nametree.c \
         source/pdf/pdf-object.c source/pdf/pdf-op-buffer.c source/pdf/pdf-op-color.c source/pdf/pdf-op-filter.c \
         source/pdf/pdf-op-run.c source/pdf/pdf-outline.c source/pdf/pdf-page.c source/pdf/pdf-parse.c \
         source/pdf/pdf-pattern.c source/pdf/pdf-recolor.c source/pdf/pdf-repair.c source/pdf/pdf-resources.c \
         source/pdf/pdf-run.c source/pdf/pdf-shade-recolor.c source/pdf/pdf-shade.c source/pdf/pdf-signature.c \
         source/pdf/pdf-store.c source/pdf/pdf-stream.c source/pdf/pdf-subset.c source/pdf/pdf-type3.c \
         source/pdf/pdf-unicode.c source/pdf/pdf-util.c source/pdf/pdf-write.c source/pdf/pdf-xobject.c \
         source/pdf/pdf-xref.c source/pdf/pdf-zugferd.c

# fonts
SRC_C += \
         thirdparty/freetype/src/base/ftbase.c thirdparty/freetype/src/base/ftbbox.c \
         thirdparty/freetype/src/base/ftbitmap.c thirdparty/freetype/src/base/ftdebug.c \
         thirdparty/freetype/src/base/ftfstype.c thirdparty/freetype/src/base/ftgasp.c \
         thirdparty/freetype/src/base/ftglyph.c thirdparty/freetype/src/base/ftinit.c \
         thirdparty/freetype/src/base/ftstroke.c thirdparty/freetype/src/base/ftsynth.c \
         thirdparty/freetype/src/base/ftsystem.c thirdparty/freetype/src/base/fttype1.c

# fonts
SRC_C += \
         thirdparty/freetype/src/cff/cff.c

# fonts
SRC_C += \
         thirdparty/freetype/src/cid/type1cid.c

# fonts
SRC_C += \
         thirdparty/freetype/src/psaux/psaux.c

# fonts
SRC_C += \
         thirdparty/freetype/src/pshinter/pshinter.c

# fonts
SRC_C += \
         thirdparty/freetype/src/psnames/psnames.c

# fonts
SRC_C += \
         thirdparty/freetype/src/raster/raster.c

# fonts
SRC_C += \
         thirdparty/freetype/src/sfnt/sfnt.c

# fonts
SRC_C += \
         thirdparty/freetype/src/smooth/smooth.c

# fonts
SRC_C += \
         thirdparty/freetype/src/truetype/truetype.c

# fonts
SRC_C += \
         thirdparty/freetype/src/type1/type1.c

# JPEG
SRC_C += \
         thirdparty/libjpeg/jaricom.c thirdparty/libjpeg/jcapimin.c thirdparty/libjpeg/jcapistd.c \
         thirdparty/libjpeg/jcarith.c thirdparty/libjpeg/jccoefct.c thirdparty/libjpeg/jccolor.c \
         thirdparty/libjpeg/jcdctmgr.c thirdparty/libjpeg/jchuff.c thirdparty/libjpeg/jcinit.c \
         thirdparty/libjpeg/jcmainct.c thirdparty/libjpeg/jcmarker.c thirdparty/libjpeg/jcmaster.c \
         thirdparty/libjpeg/jcomapi.c thirdparty/libjpeg/jcparam.c thirdparty/libjpeg/jcprepct.c \
         thirdparty/libjpeg/jcsample.c thirdparty/libjpeg/jdapimin.c thirdparty/libjpeg/jdapistd.c \
         thirdparty/libjpeg/jdarith.c thirdparty/libjpeg/jdatadst.c thirdparty/libjpeg/jdatasrc.c \
         thirdparty/libjpeg/jdcoefct.c thirdparty/libjpeg/jdcolor.c thirdparty/libjpeg/jddctmgr.c \
         thirdparty/libjpeg/jdhuff.c thirdparty/libjpeg/jdinput.c thirdparty/libjpeg/jdmainct.c \
         thirdparty/libjpeg/jdmarker.c thirdparty/libjpeg/jdmaster.c thirdparty/libjpeg/jdmerge.c \
         thirdparty/libjpeg/jdpostct.c thirdparty/libjpeg/jdsample.c thirdparty/libjpeg/jdtrans.c \
         thirdparty/libjpeg/jerror.c thirdparty/libjpeg/jfdctflt.c thirdparty/libjpeg/jfdctfst.c \
         thirdparty/libjpeg/jfdctint.c thirdparty/libjpeg/jidctflt.c thirdparty/libjpeg/jidctfst.c \
         thirdparty/libjpeg/jidctint.c thirdparty/libjpeg/jmemmgr.c thirdparty/libjpeg/jquant1.c \
         thirdparty/libjpeg/jquant2.c thirdparty/libjpeg/jutils.c

# zlib
SRC_C += \
         thirdparty/zlib/adler32.c thirdparty/zlib/compress.c thirdparty/zlib/crc32.c thirdparty/zlib/deflate.c \
         thirdparty/zlib/inffast.c thirdparty/zlib/inflate.c thirdparty/zlib/inftrees.c thirdparty/zlib/trees.c \
         thirdparty/zlib/uncompr.c thirdparty/zlib/zutil.c

# JBIG2 (scans)
SRC_C += \
         thirdparty/jbig2dec/jbig2.c thirdparty/jbig2dec/jbig2_arith.c thirdparty/jbig2dec/jbig2_arith_iaid.c \
         thirdparty/jbig2dec/jbig2_arith_int.c thirdparty/jbig2dec/jbig2_generic.c \
         thirdparty/jbig2dec/jbig2_halftone.c thirdparty/jbig2dec/jbig2_huffman.c \
         thirdparty/jbig2dec/jbig2_hufftab.c thirdparty/jbig2dec/jbig2_image.c thirdparty/jbig2dec/jbig2_mmr.c \
         thirdparty/jbig2dec/jbig2_page.c thirdparty/jbig2dec/jbig2_refinement.c \
         thirdparty/jbig2dec/jbig2_segment.c thirdparty/jbig2dec/jbig2_symbol_dict.c \
         thirdparty/jbig2dec/jbig2_text.c

# JPEG 2000
SRC_C += \
         thirdparty/openjpeg/src/lib/openjp2/bio.c thirdparty/openjpeg/src/lib/openjp2/cio.c \
         thirdparty/openjpeg/src/lib/openjp2/dwt.c thirdparty/openjpeg/src/lib/openjp2/event.c \
         thirdparty/openjpeg/src/lib/openjp2/function_list.c thirdparty/openjpeg/src/lib/openjp2/ht_dec.c \
         thirdparty/openjpeg/src/lib/openjp2/image.c thirdparty/openjpeg/src/lib/openjp2/invert.c \
         thirdparty/openjpeg/src/lib/openjp2/j2k.c thirdparty/openjpeg/src/lib/openjp2/jp2.c \
         thirdparty/openjpeg/src/lib/openjp2/mct.c thirdparty/openjpeg/src/lib/openjp2/mqc.c \
         thirdparty/openjpeg/src/lib/openjp2/openjpeg.c thirdparty/openjpeg/src/lib/openjp2/pi.c \
         thirdparty/openjpeg/src/lib/openjp2/sparse_array.c thirdparty/openjpeg/src/lib/openjp2/t1.c \
         thirdparty/openjpeg/src/lib/openjp2/t2.c thirdparty/openjpeg/src/lib/openjp2/tcd.c \
         thirdparty/openjpeg/src/lib/openjp2/tgt.c thirdparty/openjpeg/src/lib/openjp2/thread.c

# third-party code lies next to MuPDF: src/lib/mupdf, src/lib/thirdparty
vpath %.c $(MUPDF_DIR)
vpath %.c $(MUPDF_DIR)/..

CC_DEF += -DFZ_ENABLE_PDF=1 -DFZ_ENABLE_XPS=0 -DFZ_ENABLE_SVG=0 -DFZ_ENABLE_CBZ=0 -DFZ_ENABLE_IMG=0 -DFZ_ENABLE_HTML=0 -DFZ_ENABLE_EPUB=0 -DFZ_ENABLE_FB2=0 -DFZ_ENABLE_MOBI=0 -DFZ_ENABLE_TXT=0 -DFZ_ENABLE_OFFICE=0 -DFZ_ENABLE_OCR_OUTPUT=0 -DFZ_ENABLE_ODT_OUTPUT=0 -DFZ_ENABLE_DOCX_OUTPUT=0 -DFZ_ENABLE_JPX=1 -DFZ_ENABLE_BROTLI=0 -DFZ_ENABLE_JS=0 -DFZ_ENABLE_ICC=0 -DFZ_ENABLE_BARCODE=0 -DFZ_ENABLE_HTML_ENGINE=0 -DTOFU -DTOFU_CJK -DTOFU_EMOJI -DTOFU_HISTORIC -DTOFU_SYMBOL -DTOFU_SIL
CC_DEF += -DFT_CONFIG_MODULES_H=\"slimftmodules.h\" -DFT_CONFIG_OPTIONS_H=\"slimftoptions.h\" -DFT2_BUILD_LIBRARY
CC_DEF += -DOPJ_STATIC -DOPJ_HAVE_INTTYPES_H -DOPJ_HAVE_STDINT_H -DUSE_JPIP -DMUTEX_pthread=0
CC_DEF += -DHAVE_UNISTD_H -DHAVE_STDARG_H -DHAVE_STDINT_H -DJBIG_EXTERNAL_MEMENTO_H=\"mupdf/memento.h\"

INC_DIR += $(addprefix $(MUPDF_DIR)/,include scripts/freetype scripts/libjpeg scripts/openjpeg)
INC_DIR += $(addprefix $(MUPDF_DIR)/../thirdparty/,freetype/include libjpeg zlib jbig2dec openjpeg/src/lib/openjp2)

# sizes from a hostile file may overflow: defined wrap-around instead of surprises by the optimizer
CC_OPT  += -fwrapv -ffunction-sections -fdata-sections
CC_WARN  =
LIBS    += libc libm
