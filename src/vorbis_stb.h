/* A libvorbisfile-ból használt néhány hívás az stb_vorbis fölött (Android: nem kell külön libvorbis). */
#ifndef FX_VORBIS_STB_H
#define FX_VORBIS_STB_H
#define STB_VORBIS_HEADER_ONLY
#include "../third_party/stb_vorbis.c"

typedef struct { long rate; int channels; } vorbis_info;
typedef struct { stb_vorbis *v; vorbis_info vi; } OggVorbis_File;

static int ov_fopen(const char *path, OggVorbis_File *f)
{
    int err = 0;
    f->v = stb_vorbis_open_filename(path, &err, NULL);
    if (!f->v) return -1;
    stb_vorbis_info i = stb_vorbis_get_info(f->v);
    f->vi.rate = (long)i.sample_rate; f->vi.channels = i.channels;
    return 0;
}
static vorbis_info *ov_info(OggVorbis_File *f, int link) { (void)link; return f->v ? &f->vi : NULL; }
static void ov_clear(OggVorbis_File *f) { if (f->v) stb_vorbis_close(f->v); f->v = NULL; }
/* 16 bites sztereó minták; a visszatérési érték bájt */
static long ov_read(OggVorbis_File *f, char *buf, int len, int be, int word, int sgned, int *bs)
{
    (void)be; (void)word; (void)sgned;
    *bs = 0;
    return 4L * stb_vorbis_get_samples_short_interleaved(f->v, 2, (short *)buf, len / 2);
}
static int ov_pcm_seek(OggVorbis_File *f, long pos) { return (pos == 0 ? stb_vorbis_seek_start(f->v) : stb_vorbis_seek(f->v, (unsigned)pos)) ? 0 : -1; }
static double ov_time_total(OggVorbis_File *f, int link) { (void)link; return stb_vorbis_stream_length_in_seconds(f->v); }
#endif
