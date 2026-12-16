#include "core.h"
#include <QFile>
#include <string.h>
#include <QAudioOutput>
#include <QAudioFormat>
#include <QIODevice>
static QAudioOutput* g_ao = 0; static QIODevice* g_aio = 0;

extern "C" {
void retro_set_environment(retro_environment_t);
void retro_set_video_refresh(retro_video_refresh_t);
void retro_set_audio_sample(retro_audio_sample_t);
void retro_set_audio_sample_batch(retro_audio_sample_batch_t);
void retro_set_input_poll(retro_input_poll_t);
void retro_set_input_state(retro_input_state_t);
void retro_init(void); void retro_deinit(void);
bool retro_load_game(const struct retro_game_info*);
void retro_unload_game(void); void retro_run(void);
void retro_get_system_av_info(struct retro_system_av_info*);
void retro_set_controller_port_device(unsigned, unsigned);
}

static void defVar(QMap<QByteArray,QByteArray>& m, const char* k, const char* v) {
    if (!m.contains(QByteArray(k))) m[QByteArray(k)] = QByteArray(v);
}

Core& Core::get() { static Core c; return c; }

bool Core::envCb(unsigned cmd, void* data) {
    Core& c = get();
    switch (cmd) {
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
        c.m_fmt = *(int*)data; return true;
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
        *(const char**)data = c.m_sys.constData(); return true;
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
        *(const char**)data = c.m_save.constData(); return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
        retro_variable* v = (retro_variable*)data;
        QMap<QByteArray,QByteArray>::iterator it = c.m_vars.find(v->key);
        if (it == c.m_vars.end()) return false;
        v->value = it.value().constData(); return true; }
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
        *(bool*)data = c.m_dirty; c.m_dirty = false; return true;
    case RETRO_ENVIRONMENT_SET_VARIABLES:
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2:
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2_INTL:
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_INTL:
    case RETRO_ENVIRONMENT_SET_CONTROLLER_INFO:
    case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS:
        return true;
    default: return false;
    }
}

void Core::videoCb(const void* d, unsigned w, unsigned h, size_t pitch) {
    if (!d) return;
    Core& c = get();
    if (c.m_frame.width() != (int)w || c.m_frame.height() != (int)h)
        c.m_frame = QImage(w, h, QImage::Format_RGB16);
    for (unsigned y = 0; y < h; y++)
        memcpy(c.m_frame.scanLine(y), (const char*)d + y*pitch, w*2);
}

void Core::audioCb(int16_t, int16_t) {}
size_t Core::audioBatchCb(const int16_t* d, size_t frames) {
    if (g_aio && g_ao->bytesFree() >= (int)(frames*4)) g_aio->write((const char*)d, frames*4);
    return frames; }
void Core::pollCb() {}
int16_t Core::inputCb(unsigned port, unsigned dev, unsigned, unsigned id) {
    if (port != 0 || dev != RETRO_DEVICE_JOYPAD || id > 15) return 0;
    return get().m_pad[id];
}

bool Core::load(const QString& iso, const QString& sys, const QString& save) {
    Core& c = *this;
    c.m_sys = sys.toLocal8Bit(); c.m_save = save.toLocal8Bit();
    // Nokia E6 Symbian Anna (ARM11): mulai dengan interpreter untuk kompatibilitas.
    // Dynarec memerlukan executable memory melalui RChunk; belum diimplementasikan.
    c.m_vars["pcsx_rearmed_drc"] = "disabled";
    defVar(c.m_vars, "pcsx_rearmed_frameskip_type", "auto");
    c.m_vars["pcsx_rearmed_spu_reverb"] = "disabled";
    c.m_vars["pcsx_rearmed_spu_interpolation"] = "off";
    c.m_vars["pcsx_rearmed_dithering"] = "disabled";
    // Pencahayaan harus ON: bila OFF tekstur ber-shading (mis. rumput Harvest Moon) tampil abu-abu.
    defVar(c.m_vars, "pcsx_rearmed_gpu_unai_lighting", "enabled");
    defVar(c.m_vars, "pcsx_rearmed_gpu_unai_blending", "disabled");
    defVar(c.m_vars, "pcsx_rearmed_show_bios_bootlogo", "enabled");
    retro_set_environment(envCb);
    retro_set_video_refresh(videoCb);
    retro_set_audio_sample(audioCb);
    retro_set_audio_sample_batch(audioBatchCb);
    retro_set_input_poll(pollCb);
    retro_set_input_state(inputCb);
    retro_init();
    QByteArray p = iso.toLocal8Bit();
    retro_game_info gi; memset(&gi, 0, sizeof gi); gi.path = p.constData();
    if (!retro_load_game(&gi)) { retro_deinit(); return false; }
    retro_system_av_info av; retro_get_system_av_info(&av);
    m_fps = av.timing.fps > 1 ? av.timing.fps : 60.0;
    QAudioFormat f; f.setFrequency((int)av.timing.sample_rate); f.setChannels(2); f.setSampleSize(16);
    f.setCodec("audio/pcm"); f.setByteOrder(QAudioFormat::LittleEndian); f.setSampleType(QAudioFormat::SignedInt);
    g_ao = new QAudioOutput(f); g_ao->setBufferSize(16384); g_aio = g_ao->start();
    m_running = true; return true;
}
void Core::unload() { if (!m_running) return; retro_unload_game(); retro_deinit(); m_running = false;
    if (g_ao) { g_ao->stop(); delete g_ao; g_ao = 0; g_aio = 0; } }
void Core::runFrame() { if (m_running) retro_run(); }
void Core::setButton(unsigned id, bool down) { if (id < 16) m_pad[id] = down ? 1 : 0; }
