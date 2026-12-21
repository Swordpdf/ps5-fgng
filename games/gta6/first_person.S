/* first_person.S - the code of the built-in patch vi-first-person (games/gta6/patches_vipatch.c v79), kept to be read and
 * made again (tools/gen_first_person.sh). SPDX-License-Identifier: GPL-3.0-or-later
 *
 * DERIVED FROM VI-Patch's "First person" by ZiZc3: its conditions, its two ways in and out and its combo (R3 + D-pad
 * Right) are ZiZc3's. Added here: a request word, so core/extras.c can ask for the same switch without any button reaching
 * the game, and counters it reads (struct ng_extras, common/ng_extras.h).
 *
 * The follow camera's update (rbx = the camera) jumps here from 0x4bbe045 in place of
 *   cmp byte [rbx+0xd4], 1; mov eax, [rbx+0x98]; je 0x4bbed4e
 * eax = the camera's state (2 = first person) on every way out, as the game's code after it expects; ecx is free there.
 */
    .intel_syntax noprefix
    .text
    .globl _start
_start:
    inc dword ptr [rip + x_beat]
    mov eax, dword ptr [rbx + 0x98]
    cmp eax, 2
    jne 1f
    inc dword ptr [rip + x_fp]
1:  cmp byte ptr [rbx + 0xd4], 1
    je g_d4
    cmp qword ptr [rbp - 0x80], 0
    je g_on
    cmp byte ptr [rbx + 0xd0], 0
    jne g_on
    cmp word ptr [rbx + 0xd6], 0
    jne g_on
    cmp dword ptr [rip + x_req], 0
    jne 2f
    mov ecx, dword ptr [rip + g_pad_now]
    and ecx, 0x2400
    cmp ecx, 0x2400
    jne g_on
    mov ecx, dword ptr [rip + g_pad_before]
    and ecx, 0x2400
    cmp ecx, 0x2400
    je g_on
    or dword ptr [rip + g_pad_before], 0x2400
2:  test eax, eax
    jne 3f
    mov dword ptr [rip + x_req], eax
    inc dword ptr [rip + x_enter]
    jmp g_enter
3:  cmp eax, 2
    jne g_on
    xor eax, eax
    mov dword ptr [rip + x_req], eax
    mov qword ptr [rip + x_cam], rbx
    movabs rcx, 0x200000000
    mov qword ptr [rbx + 0x98], rcx
    jmp g_on
