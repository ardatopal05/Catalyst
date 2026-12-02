// miniaudio'nun ve Ogg Vorbis çözücüsünün (stb_vorbis, miniaudio'nun extras klasöründen) derlendiği tek dosya.
// Sıra miniaudio'nun belgelediği gibi: önce stb_vorbis'in bildirimleri (miniaudio Vorbis desteğini bununla açar), sonra
// miniaudio, en son stb_vorbis'in kendisi. Üçüncü parti kod: bizim uyarı seviyemiz uygulanmaz.
#pragma warning(push, 0)
#define STB_VORBIS_HEADER_ONLY
#include <miniaudio/extras/stb_vorbis.c>

#define MINIAUDIO_IMPLEMENTATION
#include "Audio/Miniaudio.h"

#undef STB_VORBIS_HEADER_ONLY
#include <miniaudio/extras/stb_vorbis.c>
#pragma warning(pop)
