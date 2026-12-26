#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspctrl.h>
#include <pspaudio.h>
#include <pspge.h>
#include <psppower.h>
#include <psprtc.h>
#include <stdint.h>
#include "game.h"

PSP_MODULE_INFO("NightPorter", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

static volatile int running = 1;
static int exit_cb(int a, int b, void *c){ (void)a;(void)b;(void)c; running = 0; return 0; }
static int cb_thread(SceSize n, void *p){
  (void)n;(void)p;
  sceKernelRegisterExitCallback(sceKernelCreateCallback("exit", exit_cb, NULL));
  sceKernelSleepThreadCB();
  return 0;
}

static int audio_thread(SceSize n, void *p){
  (void)n;(void)p;
  static int16_t buf[2][2048] __attribute__((aligned(64)));
  int ch = sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL, 1024, PSP_AUDIO_FORMAT_STEREO), i = 0;
  while(running && ch >= 0){
    game_audio(buf[i], 1024);
    sceAudioOutputPannedBlocking(ch, PSP_AUDIO_VOLUME_MAX, PSP_AUDIO_VOLUME_MAX, buf[i]);
    i ^= 1;
  }
  return 0;
}

int main(void){
  int th = sceKernelCreateThread("cb", cb_thread, 0x11, 0xFA0, 0, 0);
  if(th >= 0) sceKernelStartThread(th, 0, 0);
  scePowerSetClockFrequency(333, 333, 166);
  sceDisplaySetMode(0, W, H);
  sceCtrlSetSamplingCycle(0);
  sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
  uint32_t *vram = (uint32_t *)(0x40000000 | (uintptr_t)sceGeEdramGetAddr());
  int back = 1;
  u64 last, now;
  sceRtcGetCurrentTick(&last);
  game_reset();
  int au = sceKernelCreateThread("audio", audio_thread, 0x12, 0x4000, PSP_THREAD_ATTR_USER, 0);
  if(au >= 0) sceKernelStartThread(au, 0, 0);
  while(running){
    SceCtrlData pad;
    sceCtrlReadBufferPositive(&pad, 1);
    unsigned b = pad.Buttons;
    Input in = {0};
    in.fwd = ((b & PSP_CTRL_UP) || pad.Ly < 64) - ((b & PSP_CTRL_DOWN) || pad.Ly > 192);
    in.turn = ((b & PSP_CTRL_RIGHT) || pad.Lx > 192) - ((b & PSP_CTRL_LEFT) || pad.Lx < 64);
    in.strafe = !!(b & PSP_CTRL_RTRIGGER) - !!(b & PSP_CTRL_LTRIGGER);
    in.run = !!(b & PSP_CTRL_CROSS);
    in.light = !!(b & PSP_CTRL_SQUARE);
    in.use = !!(b & PSP_CTRL_CIRCLE);
    in.start = !!(b & PSP_CTRL_START);
    sceRtcGetCurrentTick(&now);
    float dt = (now - last) / (float)sceRtcGetTickResolution();
    last = now;
    if(dt > 0.1f) dt = 0.1f;
    game_update(&in, dt);
    uint32_t *fb = vram + back * 512 * H;
    game_render(fb, 512);
    sceDisplayWaitVblankStart();
    sceDisplaySetFrameBuf((void *)fb, 512, PSP_DISPLAY_PIXEL_FORMAT_8888, PSP_DISPLAY_SETBUF_IMMEDIATE);
    back ^= 1;
  }
  sceKernelExitGame();
  return 0;
}
