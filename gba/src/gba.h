#pragma once
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32;
typedef signed char s8; typedef short s16; typedef int s32;
#define REG16(a) (*(volatile u16*)(a))
#define REG32(a) (*(volatile u32*)(a))
#define REG_DISPCNT   REG16(0x04000000)
#define REG_VCOUNT    REG16(0x04000006)
#define REG_BLDCNT    REG16(0x04000050)
#define REG_BLDALPHA  REG16(0x04000052)
#define REG_KEYINPUT  REG16(0x04000130)
#define REG_WAITCNT   REG16(0x04000204)
#define REG_SOUND1CNT_L REG16(0x04000060)
#define REG_SOUND1CNT_H REG16(0x04000062)
#define REG_SOUND1CNT_X REG16(0x04000064)
#define REG_SOUND2CNT_L REG16(0x04000068)
#define REG_SOUND2CNT_H REG16(0x0400006C)
#define REG_SOUND4CNT_L REG16(0x04000078)
#define REG_SOUND4CNT_H REG16(0x0400007C)
#define REG_SOUNDCNT_L REG16(0x04000080)
#define REG_SOUNDCNT_H REG16(0x04000082)
#define REG_SOUNDCNT_X REG16(0x04000084)
#define VRAM   ((volatile u16*)0x06000000)
#define OBJ_VRAM ((volatile u16*)0x06014000)   /* mode 3: OBJ tiles 512+ */
#define OBJ_PAL ((volatile u16*)0x05000200)
#define OAM    ((volatile u16*)0x07000000)
#define MODE3 0x0003
#define BG2_ON 0x0400
#define OBJ_ON 0x1000
#define OBJ_1D 0x0040
enum { KEY_A=1, KEY_B=2, KEY_SELECT=4, KEY_START=8, KEY_RIGHT=16, KEY_LEFT=32, KEY_UP=64, KEY_DOWN=128, KEY_R=256, KEY_L=512 };
#define RGB15(r,g,b) ((r)|((g)<<5)|((b)<<10))
