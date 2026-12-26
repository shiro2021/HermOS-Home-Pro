#
# FFmpeg for Lyra's media Cell: the common video and sound formats, decoding only. No network, no
# devices, no filters, no encoders. The files in src/lib/ffmpeg_hermos come from FFmpeg's 'configure'
# (options: src/lib/ffmpeg_hermos/README), with what Genode's libc does not have switched off.
#
FFMPEG_DIR := $(call select_from_ports,ffmpeg_hermos)/src/lib/ffmpeg
CONF_DIR   := $(REP_DIR)/src/lib/ffmpeg_hermos

# libavutil
SRC_C += \
         libavutil/adler32.c libavutil/aes.c libavutil/aes_ctr.c libavutil/ambient_viewing_environment.c \
         libavutil/audio_fifo.c libavutil/avsscanf.c libavutil/avstring.c libavutil/base64.c libavutil/blowfish.c \
         libavutil/bprint.c libavutil/buffer.c libavutil/camellia.c libavutil/cast5.c libavutil/channel_layout.c \
         libavutil/cpu.c libavutil/crc.c libavutil/csp.c libavutil/des.c libavutil/detection_bbox.c \
         libavutil/dict.c libavutil/display.c libavutil/dovi_meta.c libavutil/downmix_info.c \
         libavutil/encryption_info.c libavutil/error.c libavutil/eval.c libavutil/executor.c libavutil/fifo.c \
         libavutil/file.c libavutil/file_open.c libavutil/film_grain_params.c libavutil/fixed_dsp.c \
         libavutil/float_dsp.c libavutil/frame.c libavutil/hash.c libavutil/hdr_dynamic_metadata.c \
         libavutil/hdr_dynamic_vivid_metadata.c libavutil/hmac.c libavutil/hwcontext.c libavutil/hwcontext_stub.c \
         libavutil/iamf.c libavutil/imgutils.c libavutil/integer.c libavutil/intmath.c libavutil/lfg.c \
         libavutil/lls.c libavutil/log.c libavutil/log2_tab.c libavutil/lzo.c \
         libavutil/mastering_display_metadata.c libavutil/mathematics.c libavutil/md5.c libavutil/mem.c \
         libavutil/murmur3.c libavutil/opt.c libavutil/parseutils.c libavutil/pixdesc.c libavutil/pixelutils.c \
         libavutil/random_seed.c libavutil/rational.c libavutil/rc4.c libavutil/reverse.c libavutil/ripemd.c \
         libavutil/samplefmt.c libavutil/sha.c libavutil/sha512.c libavutil/slicethread.c libavutil/spherical.c \
         libavutil/stereo3d.c libavutil/tea.c libavutil/threadmessage.c libavutil/time.c libavutil/timecode.c \
         libavutil/timestamp.c libavutil/tree.c libavutil/twofish.c libavutil/tx.c libavutil/tx_double.c \
         libavutil/tx_float.c libavutil/tx_int32.c libavutil/utils.c libavutil/uuid.c libavutil/version.c \
         libavutil/video_enc_params.c libavutil/video_hint.c libavutil/x86/cpu.c libavutil/x86/fixed_dsp_init.c \
         libavutil/x86/float_dsp_init.c libavutil/x86/imgutils_init.c libavutil/x86/lls_init.c \
         libavutil/x86/tx_float_init.c libavutil/xga_font_data.c libavutil/xtea.c

# libswresample
SRC_C += \
         libswresample/audioconvert.c libswresample/dither.c libswresample/options.c libswresample/rematrix.c \
         libswresample/resample.c libswresample/resample_dsp.c libswresample/swresample.c \
         libswresample/swresample_frame.c libswresample/version.c libswresample/x86/audio_convert_init.c \
         libswresample/x86/rematrix_init.c libswresample/x86/resample_init.c

# libswscale
SRC_C += \
         libswscale/alphablend.c libswscale/gamma.c libswscale/half2float.c libswscale/hscale.c \
         libswscale/hscale_fast_bilinear.c libswscale/input.c libswscale/options.c libswscale/output.c \
         libswscale/rgb2rgb.c libswscale/slice.c libswscale/swscale.c libswscale/swscale_unscaled.c \
         libswscale/utils.c libswscale/version.c libswscale/vscale.c libswscale/x86/hscale_fast_bilinear_simd.c \
         libswscale/x86/rgb2rgb.c libswscale/x86/swscale.c libswscale/x86/yuv2rgb.c libswscale/yuv2rgb.c

# libavcodec
SRC_C += \
         libavcodec/aac/aacdec.c libavcodec/aac/aacdec_ac.c libavcodec/aac/aacdec_float.c \
         libavcodec/aac/aacdec_lpd.c libavcodec/aac/aacdec_tab.c libavcodec/aac/aacdec_usac.c \
         libavcodec/aac_ac3_parser.c libavcodec/aac_parser.c libavcodec/aacps_common.c libavcodec/aacps_float.c \
         libavcodec/aacpsdsp_float.c libavcodec/aacsbr.c libavcodec/aactab.c libavcodec/ac3.c \
         libavcodec/ac3_channel_layout_tab.c libavcodec/ac3_parser.c libavcodec/ac3dec_data.c \
         libavcodec/ac3dec_float.c libavcodec/ac3dsp.c libavcodec/ac3tab.c libavcodec/adts_header.c \
         libavcodec/adts_parser.c libavcodec/alac.c libavcodec/alac_data.c libavcodec/alacdsp.c \
         libavcodec/allcodecs.c libavcodec/aom_film_grain.c libavcodec/atsc_a53.c libavcodec/avcodec.c \
         libavcodec/avdct.c libavcodec/avfft.c libavcodec/bitstream.c libavcodec/bitstream_filters.c \
         libavcodec/blockdsp.c libavcodec/bsf.c libavcodec/bsf/aac_adtstoasc.c libavcodec/bsf/h264_mp4toannexb.c \
         libavcodec/bsf/vp9_superframe_split.c libavcodec/bswapdsp.c libavcodec/cabac.c libavcodec/cbrt_data.c \
         libavcodec/codec_desc.c libavcodec/codec_par.c libavcodec/container_fifo.c libavcodec/d3d11va.c \
         libavcodec/dct32_fixed.c libavcodec/dct32_float.c libavcodec/decode.c libavcodec/dirac.c \
         libavcodec/dovi_rpu.c libavcodec/dovi_rpudec.c libavcodec/dv_profile.c libavcodec/dynamic_hdr_vivid.c \
         libavcodec/eac3_data.c libavcodec/encode.c libavcodec/error_resilience.c libavcodec/exif.c \
         libavcodec/faandct.c libavcodec/faanidct.c libavcodec/fdctdsp.c libavcodec/flac.c \
         libavcodec/flac_parser.c libavcodec/flacdata.c libavcodec/flacdec.c libavcodec/flacdsp.c \
         libavcodec/fmtconvert.c libavcodec/get_buffer.c libavcodec/golomb.c libavcodec/h263.c \
         libavcodec/h263_parser.c libavcodec/h263data.c libavcodec/h263dec.c libavcodec/h263dsp.c \
         libavcodec/h2645_parse.c libavcodec/h2645_sei.c libavcodec/h2645_vui.c libavcodec/h2645data.c \
         libavcodec/h264_cabac.c libavcodec/h264_cavlc.c libavcodec/h264_direct.c libavcodec/h264_loopfilter.c \
         libavcodec/h264_mb.c libavcodec/h264_parse.c libavcodec/h264_parser.c libavcodec/h264_picture.c \
         libavcodec/h264_ps.c libavcodec/h264_refs.c libavcodec/h264_sei.c libavcodec/h264_slice.c \
         libavcodec/h264chroma.c libavcodec/h264data.c libavcodec/h264dec.c libavcodec/h264dsp.c \
         libavcodec/h264idct.c libavcodec/h264pred.c libavcodec/h264qpel.c libavcodec/h274.c \
         libavcodec/hevc/cabac.c libavcodec/hevc/data.c libavcodec/hevc/dsp.c libavcodec/hevc/filter.c \
         libavcodec/hevc/hevcdec.c libavcodec/hevc/mvs.c libavcodec/hevc/parse.c libavcodec/hevc/parser.c \
         libavcodec/hevc/pred.c libavcodec/hevc/ps.c libavcodec/hevc/refs.c libavcodec/hevc/sei.c \
         libavcodec/hpeldsp.c libavcodec/idctdsp.c libavcodec/imgconvert.c libavcodec/ituh263dec.c \
         libavcodec/jfdctfst.c libavcodec/jfdctint.c libavcodec/jni.c libavcodec/jpegtables.c \
         libavcodec/jrevdct.c libavcodec/kbdwin.c libavcodec/lcevcdec.c libavcodec/mathtables.c \
         libavcodec/me_cmp.c libavcodec/mediacodec.c libavcodec/mjpeg_parser.c libavcodec/mjpegdec.c \
         libavcodec/mjpegdec_common.c libavcodec/mpeg12.c libavcodec/mpeg12data.c libavcodec/mpeg12dec.c \
         libavcodec/mpeg12framerate.c libavcodec/mpeg4audio.c libavcodec/mpeg4audio_sample_rates.c \
         libavcodec/mpeg4video.c libavcodec/mpeg4video_parser.c libavcodec/mpeg4videodec.c \
         libavcodec/mpeg4videodsp.c libavcodec/mpeg_er.c libavcodec/mpegaudio.c libavcodec/mpegaudio_parser.c \
         libavcodec/mpegaudiodata.c libavcodec/mpegaudiodec_common.c libavcodec/mpegaudiodec_float.c \
         libavcodec/mpegaudiodecheader.c libavcodec/mpegaudiodsp.c libavcodec/mpegaudiodsp_data.c \
         libavcodec/mpegaudiodsp_fixed.c libavcodec/mpegaudiodsp_float.c libavcodec/mpegaudiotabs.c \
         libavcodec/mpegpicture.c libavcodec/mpegutils.c libavcodec/mpegvideo.c libavcodec/mpegvideo_dec.c \
         libavcodec/mpegvideo_motion.c libavcodec/mpegvideo_parser.c libavcodec/mpegvideodata.c \
         libavcodec/options.c libavcodec/opus/celt.c libavcodec/opus/dec.c libavcodec/opus/dec_celt.c \
         libavcodec/opus/dsp.c libavcodec/opus/parse.c libavcodec/opus/parser.c libavcodec/opus/pvq.c \
         libavcodec/opus/rc.c libavcodec/opus/silk.c libavcodec/opus/tab.c libavcodec/packet.c \
         libavcodec/parser.c libavcodec/parsers.c libavcodec/pcm.c libavcodec/profiles.c libavcodec/pthread.c \
         libavcodec/pthread_frame.c libavcodec/pthread_slice.c libavcodec/qpeldsp.c libavcodec/qsv_api.c \
         libavcodec/raw.c libavcodec/refstruct.c libavcodec/rl.c libavcodec/sbrdsp.c libavcodec/simple_idct.c \
         libavcodec/sinewin.c libavcodec/startcode.c libavcodec/threadprogress.c libavcodec/tiff_common.c \
         libavcodec/to_upper4.c libavcodec/utils.c libavcodec/version.c libavcodec/videodsp.c libavcodec/vlc.c \
         libavcodec/vorbis.c libavcodec/vorbis_data.c libavcodec/vorbis_parser.c libavcodec/vorbisdec.c \
         libavcodec/vorbisdsp.c libavcodec/vp8.c libavcodec/vp8_parser.c libavcodec/vp8data.c libavcodec/vp8dsp.c \
         libavcodec/vp9.c libavcodec/vp9_parser.c libavcodec/vp9block.c libavcodec/vp9data.c libavcodec/vp9dsp.c \
         libavcodec/vp9dsp_10bpp.c libavcodec/vp9dsp_12bpp.c libavcodec/vp9dsp_8bpp.c libavcodec/vp9lpf.c \
         libavcodec/vp9mvs.c libavcodec/vp9prob.c libavcodec/vp9recon.c libavcodec/vpx_rac.c \
         libavcodec/x86/aacpsdsp_init.c libavcodec/x86/ac3dsp_init.c libavcodec/x86/alacdsp_init.c \
         libavcodec/x86/blockdsp_init.c libavcodec/x86/bswapdsp_init.c libavcodec/x86/constants.c \
         libavcodec/x86/fdct.c libavcodec/x86/fdctdsp_init.c libavcodec/x86/flacdsp_init.c \
         libavcodec/x86/fmtconvert_init.c libavcodec/x86/h263dsp_init.c libavcodec/x86/h264_intrapred_init.c \
         libavcodec/x86/h264_qpel.c libavcodec/x86/h264chroma_init.c libavcodec/x86/h264dsp_init.c \
         libavcodec/x86/h26x/h2656dsp.c libavcodec/x86/hevcdsp_init.c libavcodec/x86/hpeldsp_init.c \
         libavcodec/x86/idctdsp_init.c libavcodec/x86/me_cmp_init.c libavcodec/x86/mpeg4videodsp.c \
         libavcodec/x86/mpegaudiodsp.c libavcodec/x86/mpegvideo.c libavcodec/x86/opusdsp_init.c \
         libavcodec/x86/qpeldsp_init.c libavcodec/x86/sbrdsp_init.c libavcodec/x86/videodsp_init.c \
         libavcodec/x86/vorbisdsp_init.c libavcodec/x86/vp8dsp_init.c libavcodec/x86/vp9dsp_init.c \
         libavcodec/x86/vp9dsp_init_10bpp.c libavcodec/x86/vp9dsp_init_12bpp.c libavcodec/x86/vp9dsp_init_16bpp.c \
         libavcodec/x86/xvididct_init.c libavcodec/xiph.c libavcodec/xvididct.c

# libavformat
SRC_C += \
         libavformat/aacdec.c libavformat/allformats.c libavformat/apetag.c libavformat/avformat.c \
         libavformat/avidec.c libavformat/avio.c libavformat/aviobuf.c libavformat/demux.c \
         libavformat/demux_utils.c libavformat/dovi_isom.c libavformat/dump.c libavformat/dv.c libavformat/file.c \
         libavformat/flac_picture.c libavformat/flacdec.c libavformat/format.c libavformat/iamf.c \
         libavformat/iamf_parse.c libavformat/iamf_reader.c libavformat/id3v1.c libavformat/id3v2.c \
         libavformat/img2.c libavformat/isom.c libavformat/isom_tags.c libavformat/matroska.c \
         libavformat/matroskadec.c libavformat/metadata.c libavformat/mov.c libavformat/mov_chan.c \
         libavformat/mov_esds.c libavformat/mp3dec.c libavformat/mpeg.c libavformat/mpegts.c libavformat/mux.c \
         libavformat/mux_utils.c libavformat/oggdec.c libavformat/oggparsecelt.c libavformat/oggparsedirac.c \
         libavformat/oggparseflac.c libavformat/oggparseogm.c libavformat/oggparseopus.c \
         libavformat/oggparseskeleton.c libavformat/oggparsespeex.c libavformat/oggparsetheora.c \
         libavformat/oggparsevorbis.c libavformat/oggparsevp8.c libavformat/options.c libavformat/os_support.c \
         libavformat/pcm.c libavformat/protocols.c libavformat/qtpalette.c libavformat/rawdec.c \
         libavformat/replaygain.c libavformat/riff.c libavformat/riffdec.c libavformat/rmsipr.c libavformat/sdp.c \
         libavformat/seek.c libavformat/url.c libavformat/utils.c libavformat/version.c \
         libavformat/vorbiscomment.c libavformat/wavdec.c

# the fast paths for x86, chosen at run time by what the CPU can do
FF_ASM := \
         libavcodec/x86/aacpsdsp.asm libavcodec/x86/ac3dsp.asm libavcodec/x86/ac3dsp_downmix.asm \
         libavcodec/x86/alacdsp.asm libavcodec/x86/blockdsp.asm libavcodec/x86/bswapdsp.asm \
         libavcodec/x86/dct32.asm libavcodec/x86/flacdsp.asm libavcodec/x86/fmtconvert.asm \
         libavcodec/x86/fpel.asm libavcodec/x86/h263_loopfilter.asm libavcodec/x86/h264_chromamc.asm \
         libavcodec/x86/h264_chromamc_10bit.asm libavcodec/x86/h264_deblock.asm \
         libavcodec/x86/h264_deblock_10bit.asm libavcodec/x86/h264_idct.asm libavcodec/x86/h264_idct_10bit.asm \
         libavcodec/x86/h264_intrapred.asm libavcodec/x86/h264_intrapred_10bit.asm \
         libavcodec/x86/h264_qpel_10bit.asm libavcodec/x86/h264_qpel_8bit.asm libavcodec/x86/h264_weight.asm \
         libavcodec/x86/h264_weight_10bit.asm libavcodec/x86/h26x/h2656_inter.asm libavcodec/x86/hevc_add_res.asm \
         libavcodec/x86/hevc_deblock.asm libavcodec/x86/hevc_idct.asm libavcodec/x86/hevc_mc.asm \
         libavcodec/x86/hevc_sao.asm libavcodec/x86/hevc_sao_10bit.asm libavcodec/x86/hpeldsp.asm \
         libavcodec/x86/idctdsp.asm libavcodec/x86/imdct36.asm libavcodec/x86/me_cmp.asm \
         libavcodec/x86/opusdsp.asm libavcodec/x86/qpel.asm libavcodec/x86/qpeldsp.asm libavcodec/x86/sbrdsp.asm \
         libavcodec/x86/simple_idct10.asm libavcodec/x86/videodsp.asm libavcodec/x86/vorbisdsp.asm \
         libavcodec/x86/vp8dsp.asm libavcodec/x86/vp8dsp_loopfilter.asm libavcodec/x86/vp9intrapred.asm \
         libavcodec/x86/vp9intrapred_16bpp.asm libavcodec/x86/vp9itxfm.asm libavcodec/x86/vp9itxfm_16bpp.asm \
         libavcodec/x86/vp9lpf.asm libavcodec/x86/vp9lpf_16bpp.asm libavcodec/x86/vp9mc.asm \
         libavcodec/x86/vp9mc_16bpp.asm libavcodec/x86/xvididct.asm libavutil/x86/cpuid.asm \
         libavutil/x86/fixed_dsp.asm libavutil/x86/float_dsp.asm libavutil/x86/imgutils.asm libavutil/x86/lls.asm \
         libavutil/x86/tx_float.asm libswresample/x86/audio_convert.asm libswresample/x86/rematrix.asm \
         libswresample/x86/resample.asm libswscale/x86/input.asm libswscale/x86/output.asm \
         libswscale/x86/range_convert.asm libswscale/x86/rgb_2_rgb.asm libswscale/x86/scale.asm \
         libswscale/x86/scale_avx2.asm libswscale/x86/yuv2yuvX.asm libswscale/x86/yuv_2_rgb.asm

vpath %.c   $(CONF_DIR)
vpath %.c   $(FFMPEG_DIR)
vpath %.asm $(FFMPEG_DIR)

SRC_O += $(FF_ASM:.asm=.o)

NASM_INC = -I$(CONF_DIR)/ -I$(dir $<) -I$(FFMPEG_DIR)/ $(foreach d,libavutil libavcodec libswscale libswresample,-I$(FFMPEG_DIR)/$d/x86/)

$(FF_ASM:.asm=.o): %.o: %.asm
	$(MSG_ASSEM)$@
	$(VERBOSE)mkdir -p $(dir $@)
	$(VERBOSE)nasm -f elf64 -DPIC $(NASM_INC) -Pconfig.asm -o $@ $<

INC_DIR += $(CONF_DIR) $(FFMPEG_DIR) $(FFMPEG_DIR)/libavcodec
CC_DEF  += -DHAVE_AV_CONFIG_H -D_ISOC11_SOURCE -DPIC -DBUILDING_avutil -DBUILDING_avcodec -DBUILDING_avformat
CC_DEF  += -DBUILDING_swscale -DBUILDING_swresample
CC_OPT  += -O3 -fno-math-errno -fno-signed-zeros -fwrapv
CC_WARN  =
LIBS    += libc libm
