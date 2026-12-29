// For the programs that run on the bare console after a boot from the TSOP whose check failed: the boot ROM hides itself and runs on into RAM
// address 0, where a jump to us was left. Flat 32-bit protected mode, interrupts off, no kernel. They print over Modxo's serial port, end with "READER done"
// and go back to Modxo with an SMC reset. Action, 16 bytes into the program, is set by rescue.py, or by whatever loads the program.
#pragma once
using u8 = unsigned char;
using u16 = unsigned short;
using u32 = unsigned int;

// Not at FFFC0000: a read of FFFFFE00, where the boot ROM was, hangs the console (2026-12-28). The chip repeats every 256 KB in the flash window.
constexpr u32 FLASH = 0xFFF80000, FLASH_SIZE = 0x40000;
constexpr u16 UART = 0x3F8, SMB = 0xC000, MODXO_MODE = 0xDEB1;

// The entry, first in the image (tsop_flasher.ld). The multiboot header is only for the test in QEMU.
__asm__(".section .entry,\"ax\"\n.globl _start\n_start: jmp 1f\n.balign 4\n.long 0x1BADB002, 0, -0x1BADB002\n.globl Action\nAction: .long 0\n"
        "1: cli\ncld\nmov $0x01880000, %esp\ncall Main\n2: hlt\njmp 2b\n.text\n");

extern "C" volatile u32 Action; // 16 bytes in

static void Out8(u16 port, u8 v) { __asm__ volatile("outb %0, %1" ::"a"(v), "Nd"(port)); }
static void Out16(u16 port, u16 v) { __asm__ volatile("outw %0, %1" ::"a"(v), "Nd"(port)); }
static u8 In8(u16 port) { u8 v; __asm__ volatile("inb %1, %0" : "=a"(v) : "Nd"(port)); return v; }
static u16 In16(u16 port) { u16 v; __asm__ volatile("inw %1, %0" : "=a"(v) : "Nd"(port)); return v; }
static void Out32(u16 port, u32 v) { __asm__ volatile("outl %0, %1" ::"a"(v), "Nd"(port)); }
static u32 In32(u16 port) { u32 v; __asm__ volatile("inl %1, %0" : "=a"(v) : "Nd"(port)); return v; }
static unsigned long long Tsc() { unsigned long long v; __asm__ volatile("rdtsc" : "=A"(v)); return v; }
static void Wait(u32 ms) { for (auto end = Tsc() + ms * 733333ull; Tsc() < end;); }

static void Char(char c) {
    for (u32 spin = 0; !(In8(UART + 5) & 0x20) && spin < 10000000; spin++);
    Out8(UART, (u8)c);
}
static void Text(const char *s) { while (*s) Char(*s++); }
static void Hex(u32 v, int digits) { while (digits--) Char("0123456789abcdef"[v >> digits * 4 & 15]); }

// SMBus and the SMC's start-up challenge as in OXOS's 2BL (oxos/kernel/boot/bl.cpp), from cromwell (GPL-2.0). Unanswered, the SMC resets the console.
static int Smc(bool read, u8 reg, u8 value) {
    for (u32 spin = 0; (In16(SMB) & 0x0800) && spin < 1000000; spin++);
    for (int retry = 0; retry < 400; retry++) {
        Out8(SMB + 4, read ? 0x21 : 0x20);
        Out8(SMB + 8, reg);
        if (!read)
            Out8(SMB + 6, value);
        Out16(SMB, 0xFFFF);
        Out8(SMB + 2, read ? 0x0A : 0x1A);
        u8 status = 0;
        for (u32 spin = 0; !(status & 0x36) && spin < 1000000; spin++)
            status = In8(SMB);
        if (status & 0x10)
            return read ? In8(SMB + 6) : 0;
    }
    return -1;
}

static bool AnswerChallenge() {
    int c[4];
    for (int i = 0; i < 4; i++)
        if ((c[i] = Smc(true, (u8)(0x1C + i), 0)) < 0)
            return false;
    u8 b1 = 0x33, b2 = 0xED;
    u8 b3 = (u8)((c[0] << 2) ^ (c[1] + 0x39) ^ (c[2] >> 2) ^ (c[3] + 0x63));
    u8 b4 = (u8)((c[0] + 0x0B) ^ (c[1] >> 2) ^ (c[2] + 0x1B));
    for (int n = 0; n < 4; n++) {
        b1 = (u8)(b1 + (b2 ^ b3));
        b2 = (u8)(b2 + (b1 ^ b4));
    }
    return Smc(false, 0x20, b1) >= 0 && Smc(false, 0x21, b2) >= 0 && Smc(false, 0x01, 0) >= 0;
}

static void Start(bool answer = true) {
    bool answered = answer && AnswerChallenge(); // first: the SMC does not wait
    // The boot ROM read the loader with the caches on, some of it while D0 was held low: without this we get those lines from the cache.
    __asm__ volatile("wbinvd\n mov %%cr0, %%eax\n or $0x40000000, %%eax\n mov %%eax, %%cr0\n wbinvd" ::: "eax", "memory");
    Text("\nREADER running, SMC ");
    Text(answered ? "answered\n" : answer ? "failed\n" : "not answered\n");
    if (answer)
        Wait(5000); // Modxo prints its recording of D0 meanwhile
}

static void Finish() {
    Text("READER done\n");
    Wait(500);
    Out8(MODXO_MODE, 0); // D0 held again: the next boot is Modxo's
    Wait(5);
    Smc(false, 0x02, 0x01); // SMC reset
}
