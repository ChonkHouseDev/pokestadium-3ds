/* Salida de audio de la Wii U (AX, sndcore2): dos voces (izquierda y derecha) que tocan en bucle un anillo de
 * muestras s16 (big-endian, como el N64) a la frecuencia del juego; AX las pasa a 48 kHz. Sale en la tele y en el
 * GamePad. Lo que ya sono se borra en cada cuadro de AX (3 ms): si el juego se detiene, se oye silencio y no el
 * anillo repetido. */
#include <coreinit/cache.h>
#include <sndcore2/core.h>
#include <sndcore2/device.h>
#include <sndcore2/voice.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <malloc.h>
#include <whb/log.h>

#define RING 32768u /* muestras por canal (1 s a 32 kHz) */
static int16_t* sBuf[2];
static AXVoice* sVoice[2];
static volatile uint32_t sW;          /* donde se escribe (muestra) */
static volatile uint32_t sR, sClr;    /* donde va tocando AX; hasta donde ya se borro */
static volatile uint64_t sWritten, sRead;
static uint32_t sFreq;
static int sOk;
static volatile uint32_t sAxFrames, sVacio, sLleno, sPush;

static void on_ax_frame(void) {
    AXVoiceOffsets o;
    if (!sOk) return;
    sAxFrames++;
    AXGetVoiceOffsets(sVoice[0], &o);
    const uint32_t r = o.currentOffset % RING;
    const uint32_t adv = (r - sR + RING) % RING;
    sR = r;
    sRead += adv;
    /* borrar lo que ya sono */
    while (sClr != r) {
        const uint32_t end = sClr < r ? r : RING;
        const uint32_t n = end - sClr;
        memset(sBuf[0] + sClr, 0, n * 2);
        memset(sBuf[1] + sClr, 0, n * 2);
        DCFlushRange(sBuf[0] + sClr, n * 2);
        DCFlushRange(sBuf[1] + sClr, n * 2);
        sClr = end % RING;
    }
}

static void set_freq(uint32_t f) {
    if (!f || f == sFreq) return;
    sFreq = f;
    for (int c = 0; c < 2; c++) {
        AXVoiceBegin(sVoice[c]);
        AXSetVoiceSrcRatio(sVoice[c], (float)f / 48000.0f);
        AXVoiceEnd(sVoice[c]);
    }
}

void wiiu_audio_init(void) {
    AXInitParams ip;
    memset(&ip, 0, sizeof ip);
    ip.renderer = AX_INIT_RENDERER_48KHZ;
    ip.pipeline = AX_INIT_PIPELINE_SINGLE;
    if (!AXIsInit()) AXInitWithParams(&ip);
    for (int c = 0; c < 2; c++) {
        sBuf[c] = (int16_t*)memalign(64, RING * 2);
        if (!sBuf[c]) return;
        memset(sBuf[c], 0, RING * 2);
        DCFlushRange(sBuf[c], RING * 2);
        sVoice[c] = AXAcquireVoice(31, NULL, NULL);
        if (!sVoice[c]) { WHBLogPrint("[aud] AX: sin voz"); return; }
        AXVoiceBegin(sVoice[c]);
        AXSetVoiceType(sVoice[c], 0);
        AXVoiceVeData ve = { 0x8000, 0 };
        AXSetVoiceVe(sVoice[c], &ve);
        AXVoiceDeviceMixData mix[6];
        memset(mix, 0, sizeof mix);
        mix[c].bus[0].volume = 0x8000; /* canal c de la salida */
        AXSetVoiceDeviceMix(sVoice[c], AX_DEVICE_TYPE_TV, 0, mix);
        AXSetVoiceDeviceMix(sVoice[c], AX_DEVICE_TYPE_DRC, 0, mix);
        AXVoiceOffsets o;
        memset(&o, 0, sizeof o);
        o.dataType = AX_VOICE_FORMAT_LPCM16;
        o.loopingEnabled = 1;
        o.loopOffset = 0;
        o.endOffset = RING - 1;
        o.currentOffset = 0;
        o.data = sBuf[c];
        AXSetVoiceOffsets(sVoice[c], &o);
        AXSetVoiceSrcType(sVoice[c], AX_VOICE_SRC_TYPE_LINEAR);
        AXSetVoiceSrcRatio(sVoice[c], 32000.0f / 48000.0f);
        AXVoiceEnd(sVoice[c]);
    }
    sFreq = 32000;
    sW = 0; sR = 0; sClr = 0; sWritten = sRead = 0;
    AXRegisterAppFrameCallback(on_ax_frame);
    /* las dos voces arrancan juntas */
    AXVoiceBegin(sVoice[0]); AXVoiceBegin(sVoice[1]);
    AXSetVoiceState(sVoice[0], AX_VOICE_STATE_PLAYING);
    AXSetVoiceState(sVoice[1], AX_VOICE_STATE_PLAYING);
    AXVoiceEnd(sVoice[1]); AXVoiceEnd(sVoice[0]);
    sOk = 1;
    WHBLogPrint("[aud] AX listo (48 kHz, tele y GamePad)");
}

/* lo que falta por sonar, en bytes del N64 (4 por muestra estereo) */
uint32_t wiiu_audio_pending(void) {
    if (!sOk) return 0;
    const int64_t p = (int64_t)(sWritten - sRead);
    return p > 0 ? (uint32_t)p * 4 : 0;
}

void wiiu_audio_push(const void* buf, uint32_t bytes, uint32_t freq) {
    if (!sOk || !bytes) return;
    set_freq(freq);
    uint32_t n = bytes / 4;
    /* se vacio (el juego se detuvo): escribir justo delante de lo que toca */
    sPush++;
    if ((int64_t)(sWritten - sRead) < 64) { sW = (sR + 64) % RING; sWritten = sRead + 64; sVacio++; }
    /* no rebasar lo que aun no suena */
    const uint32_t room = RING - 256 - (uint32_t)(sWritten - sRead);
    if (n > room) { n = room; sLleno++; }
    const int16_t* s = (const int16_t*)buf;
    uint32_t w = sW;
    for (uint32_t i = 0; i < n; i++) {
        sBuf[0][w] = s ? s[2 * i] : 0;
        sBuf[1][w] = s ? s[2 * i + 1] : 0;
        w = (w + 1) % RING;
    }
    /* al cache de datos -> memoria (AX lee de memoria) */
    const uint32_t a = sW;
    if (a + n <= RING) { DCFlushRange(sBuf[0] + a, n * 2); DCFlushRange(sBuf[1] + a, n * 2); }
    else { DCFlushRange(sBuf[0], RING * 2); DCFlushRange(sBuf[1], RING * 2); }
    sW = w;
    sWritten += n;
}
/* registro por segundo (diagnostico): cuadros de AX, entregas, veces que se vacio o se lleno, lo pendiente */
void wiiu_audio_stats(char* b, int n) {
    static uint32_t a0, p0, v0, l0;
    const int64_t pend = sOk ? (int64_t)(sWritten - sRead) : 0;
    snprintf(b, n, "ax %u entregas %u vacio %u lleno %u pendiente %d ms %u Hz", (unsigned)(sAxFrames - a0), (unsigned)(sPush - p0),
             (unsigned)(sVacio - v0), (unsigned)(sLleno - l0), (int)(pend * 1000 / (sFreq ? sFreq : 32000)), (unsigned)sFreq);
    a0 = sAxFrames; p0 = sPush; v0 = sVacio; l0 = sLleno;
}
/* registro: lo que lleva AX tocado y lo pendiente */
void wiiu_audio_log(void) {
    if (!sOk) return;
    WHBLogPrintf("[aud] tocado %u ms, pendiente %u ms, %u Hz", (unsigned)(sRead * 1000 / (sFreq ? sFreq : 32000)),
                 (unsigned)((sWritten - sRead) * 1000 / (sFreq ? sFreq : 32000)), (unsigned)sFreq);
}
