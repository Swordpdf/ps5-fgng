/* games/gta6/gametab_caves.S - NG's code for FGNG's rows in GTA VI's Settings menu (01.002.001).
 *
 * DERIVED FROM VI-Patch by ZiZc3 (no licence file): what these pieces do, and the game functions and registers they
 * use, follow VI-Patch's caves at 0x8F6B880, 0x8F6B8D0, 0x8F6B954 and 0x8F6954C (src/patches.h, array g_names).
 * Written again for NG; not published before VI-Patch's author agrees. tools/gen_gametab.py puts the numbers in front
 * of this file (.set lines), links it with the addresses, and writes the bytes into games/gta6/gametab_gen.c. The
 * loader moves the bytes to the place it finds in the game's code padding: every address outside this file is
 * reached rip-relative or by rel32, so only those fields change (the generator lists them and proves it).
 *
 * Differences from VI-Patch's caves: the texts are NG's static data (nothing is allocated for them; the only
 * allocation is the tab object's, in the tab piece, as VI-Patch and the game's own tab code make it); the register
 * piece adds the rows only to FGNG's own page (the page being built is [r12 + 0x22c]) and counts those builds, and
 * keeps the original call's rax, and counts the builds of the game's Graphics page; the tab piece keeps the argument
 * registers, calls the allocator as the game's own tab code does (edi = 0x40, nothing else set) and clears the
 * object's first 0x18 bytes before the constructor as it does, and can add a second tab of NG's (the game's Graphics
 * page, "FGNG Graphics") the same way; NG's rows sit in one run of blocks, so no pointer table.
 *
 * NG's own, not in VI-Patch's caves: the rows after the first NROWS live in NG's menu block (MROWS of them, in one run
 * of blocks from M_BLOCKS; their texts one run of keys MKEY0 .. MKEY0 + MKEYS - 1, text objects from M_OBJECTS). The
 * code reaches the block only through the word MENU, which the loader sets last, after it filled the block and read it
 * back: while MENU is 0 the pieces do what they did without the block. The generator refuses a rip-relative M_ operand.
 *
 * Also NG's own: the piece img_hook at the end, for the pause menu's image (pause_image). It is reached only by a hook
 * at the game's texture lookup that the loader writes apart from the others, and only with pause_image = 1 or 2.
 */
    .intel_syntax noprefix
    .text

/* The game's text lookup, entered by a jump at its first byte; esi = the key. NG's keys get NG's text object; every
 * other key goes to the game's own code. The image's keys are one list, lowest first, padded with 0xFFFFFFFF to
 * NKEYS_P2 (a power of two): a bisection in log2(NKEYS_P2) steps finds the first key not below esi (each step looks at
 * the last key of the lower half it may skip), then one compare. Only r10 and r11 change before the game's code. The
 * menu block's keys are one run: one compare, only while MENU is set */
.macro bisect step
.if \step
    cmp     esi, dword ptr [r10 + r11 * 4 + (\step - 1) * 4]
    jbe     .Lbisect\@
    add     r11d, \step
.Lbisect\@:
    bisect  (\step / 2)
.endif
.endm
    .globl text_hook
text_hook:
    lea     r10, [rip + TEXT_KEYS]
    xor     r11d, r11d
    bisect  (NKEYS_P2 / 2)
    cmp     esi, dword ptr [r10 + r11 * 4]
    jne     7f
    cmp     r11d, NKEYS                     /* a pad's 0xFFFFFFFF is no key */
    jb      2f
7:
.if MROWS
    mov     r10, qword ptr [rip + MENU]     /* the menu block: 0 = not filled yet */
    test    r10, r10
    jz      8f
    mov     r11d, esi
    sub     r11d, MKEY0
    cmp     r11d, MKEYS
    jae     8f
    shl     r11, 4
    lea     rax, [r10 + r11 + M_OBJECTS]
    ret
8:
.endif
    push    rbp                             /* the game's first 8 bytes, then on in the game */
    mov     rbp, rsp
    push    r15
    push    r14
    jmp     GAME_TEXT_BACK
2:  shl     r11d, 4
    lea     rax, [rip + TEXT_OBJECTS]
    add     rax, r11
    ret

/* the text objects' functions: entry 2 hands the text over, the other seven answer 0 */
    .globl text_get
text_get:
    mov     rax, qword ptr [rdi + 8]
    mov     qword ptr [rdx + 0x18], rax
    mov     eax, 1
    ret
    .globl text_none
text_none:
    xor     eax, eax
    ret

/* the attribute object {table, row record}: has(this, esi = name) and get(this, esi = name) -> the field */
    .globl attr_has
attr_has:
    call    attr_get
    test    rax, rax
    setne   al
    ret
    .globl attr_get
attr_get:
    lea     rcx, [rip + FIELDS]
1:  mov     rdx, qword ptr [rcx]
    test    rdx, rdx
    jz      2f
    cmp     esi, dword ptr [rdx]
    je      3f
    add     rcx, 16
    jmp     1b
2:  xor     eax, eax
    ret
3:  mov     rax, qword ptr [rdi + 8]
    add     rax, qword ptr [rcx + 8]
    ret

/* NG's own, not in VI-Patch's caves. The attribute object NG puts in place of the game's on a row of the tab "FGNG
 * Graphics": {this table, the game's object or 0, NG's answers}. NG's answers are a list of {the game's word with the
 * attribute's name, the answer, 0 or the one return address the answer is for}, ended by a 0 word. A question NG
 * answers gets NG's answer; every other question goes on to the game's own object, with every argument register as it
 * came (only rax, r10 and r11 change). So every reader sees the row as the game ships it, except for NG's answers. An
 * answer with a return address is given only to a call that returns there (the page question of the member add): no
 * other reader sees it. The game's table: 0 has, 8 get, 16 how many attributes. */
    .globl ovr_has
ovr_has:
    xor     eax, eax                        /* the entry of the game's table: 0 has */
    jmp     1f
    .globl ovr_get
ovr_get:
    mov     eax, 8                          /* 8 get */
1:  mov     r10, qword ptr [rdi + 16]
2:  mov     r11, qword ptr [r10]
    test    r11, r11
    jz      5f
    cmp     esi, dword ptr [r11]
    jne     3f
    mov     r11, qword ptr [r10 + 16]
    test    r11, r11
    jz      4f
    cmp     r11, qword ptr [rsp]
    je      4f
3:  add     r10, 24
    jmp     2b
4:  test    eax, eax                        /* NG's answer: get gives it, has says 1 */
    mov     rax, qword ptr [r10 + 8]
    jnz     6f
    mov     eax, 1
6:  ret
5:  mov     rdi, qword ptr [rdi + 8]        /* not NG's: the game's object, or none */
    test    rdi, rdi
    jz      7f
    mov     r10, qword ptr [rdi]
    jmp     qword ptr [r10 + rax]
7:  xor     eax, eax
    ret
    .globl ovr_count
ovr_count:
    mov     rdi, qword ptr [rdi + 8]
    test    rdi, rdi
    jz      7b
    mov     rax, qword ptr [rdi]
    jmp     qword ptr [rax + 16]

/* Where the Settings tab list is built (called in place of mov rax,[r13]; mov rdi,r13, which it does at its end):
 * one tab object more, made as the game makes its own, and a second one, "FGNG Graphics" with the game's Graphics
 * page, while the loader has set GTAB. Only with FGNG's own tab (the loader leaves the site alone otherwise). */
    .globl tab_hook
tab_hook:
    push    rbx
    push    r12
    push    r14
    push    r15
    push    rsi
    push    rdx
    push    rcx
    push    r8
    push    r9
    push    r10
    push    r11                             /* 11 pushes: the stack is 16-byte aligned for the calls */
    mov     rax, qword ptr [rbp + TAB_FRAME_REMEMBERED]
    mov     ebx, dword ptr [rax]
    lea     r14, [rip + TABDEF]
    call    tab_one
    add     dword ptr [rip + TABS], eax
    cmp     dword ptr [rip + GTAB], 1            /* 1: the tab; 0 or 2 (turned off): none */
    jne     9f
    lea     r14, [rip + TABDEF2]
    call    tab_one
    add     dword ptr [rip + GTABS], eax
9:  pop     r11
    pop     r10
    pop     r9
    pop     r8
    pop     rcx
    pop     rdx
    pop     rsi
    pop     r15
    pop     r14
    pop     r12
    pop     rbx
    mov     rax, qword ptr [r13]
    mov     rdi, r13
    ret

/* one tab: r14 = its definition, ebx = the tab the menu remembers, r13 = the tab list; eax = 1 when it was added */
tab_one:
    sub     rsp, 8                          /* 16-byte stack for the calls */
    mov     r15d, dword ptr [r13 + TAB_LIST_CURRENT]
    mov     edi, TAB_OBJECT_BYTES
    call    GAME_ALLOC
    test    rax, rax
    jz      9f
    mov     r12, rax
    xor     ecx, ecx                        /* +0x00..+0x18 zero before the constructor, as the game's own tab code */
    mov     qword ptr [rax], rcx
    mov     qword ptr [rax + 8], rcx
    mov     qword ptr [rax + 0x10], rcx
    mov     rdi, rax
    call    GAME_TAB_CTOR
    lea     rax, [rip + GAME_TAB_VTABLE]
    mov     qword ptr [r12], rax
    mov     rsi, r14                        /* the definition into the object at +0x10 */
    lea     rdi, [r12 + 0x10]
    mov     ecx, TABDEF_BYTES / 8
    cld
    rep movsq
    cmp     ebx, r15d
    sete    byte ptr [r12 + 0x38]
    mov     rdi, r13
    mov     rsi, r12
    call    GAME_TAB_APPEND
    mov     eax, 1
9:  add     rsp, 8
    ret

/* Where a settings page takes its members (called in place of the game's call there, which it makes first): when
 * the page being built is FGNG's, FGNG's rows go in too, and the build is counted. Every page built is kept in
 * LAST_PAGE, and builds of the Graphics page are counted in GCALLS (the loader reads the row pool after them). */
    .globl reg_hook
reg_hook:
    push    rbx
    push    r14
    push    r15
    call    GAME_SETTINGS_INIT
    mov     r15, rax                        /* the original call's answer, given back at the end */
    mov     eax, dword ptr [r12 + CTX_R12_WORD]
    mov     dword ptr [rip + LAST_PAGE], eax
    cmp     eax, GRAPHICS_PAGE
    jne     3f
    inc     dword ptr [rip + GCALLS]
3:  cmp     eax, dword ptr [rip + PAGE]
    jne     2f
    mov     dword ptr [rip + CTX + 0x10], eax
    mov     qword ptr [rip + CTX + 0x18], r12
    lea     rbx, [rip + BLOCKS]
    mov     r14d, NROWS
1:  lea     rdi, [rip + CTX]
    mov     rsi, rbx
    call    GAME_MEMBER_ADD
    add     rbx, BLOCK_BYTES
    dec     r14d
    jnz     1b
.if MROWS
    mov     rbx, qword ptr [rip + MENU]     /* the menu block's rows, after the image's: 0 = not filled yet */
    test    rbx, rbx
    jz      4f
    add     rbx, M_BLOCKS
    mov     r14d, MROWS
5:  lea     rdi, [rip + CTX]
    mov     rsi, rbx
    call    GAME_MEMBER_ADD
    add     rbx, BLOCK_BYTES
    dec     r14d
    jnz     5b
    inc     dword ptr [rip + MCALLS]
4:
.endif
    inc     dword ptr [rip + CALLS]
2:  mov     rax, r15
    pop     r15
    pop     r14
    pop     rbx
    ret

/* NG's own, not in VI-Patch's caves. The game's texture lookup 0x8CF0D10 (rdx = a dictionary's u64 key, ecx = a
 * texture's u32 hash, esi = flags, rdi = the image maker's object, xmm0 = the rectangle), entered by a jump at its
 * first byte that the loader writes only with pause_image = 1 or 2 (loader/gametab.c). Only the pause menu's VI (the
 * key IMG_KEY with the hash IMG_HASH) is NG's; every other request goes on into the game's own code with every
 * register as it came, but r10 (which the game's third instruction sets at once) and the flags (which the game sets
 * before it reads them). IMG_SEEN counts NG's requests. IMG_MODE 1, the proof: the hash becomes IMG_ICON, one of the
 * same dictionary's icons, and the game's own lookup goes on with it. IMG_MODE 2: NG's texture object (IMG_OBJ; 0 =
 * not ready) goes to the game's image maker as the game's own tail at 0x8CF0DF2 sends a texture it found (the same
 * two instructions first), with no store slot (0x3FFFFF), so no reference of the game's dictionary is taken. Any other
 * IMG_MODE, or no object yet: the game's own lookup. IMG_ANSWERED counts the answers. The game's first three
 * instructions are made again here: the mov names the store's bucket count by its address, so its displacement is
 * made for the place the code is put (the same bytes elsewhere would read another word) */
    .globl img_hook
img_hook:
    cmp     ecx, IMG_HASH
    jne     8f
    movabs  r10, IMG_KEY
    cmp     rdx, r10
    jne     8f
    lock inc dword ptr [rip + IMG_SEEN]
    mov     r10d, dword ptr [rip + IMG_MODE]
    cmp     r10d, 1
    jne     2f
    mov     ecx, IMG_ICON
    lock inc dword ptr [rip + IMG_ANSWERED]
    jmp     8f
2:  cmp     r10d, 2
    jne     8f
    mov     r10, qword ptr [rip + IMG_OBJ]
    test    r10, r10
    jz      8f
    lock inc dword ptr [rip + IMG_ANSWERED]
    mov     ecx, esi                        /* the game's tail from 0x8CF0DF2 */
    vshufpd xmm1, xmm0, xmm0, 1
    mov     rsi, r10
    xor     edx, edx
    xor     r9d, r9d
    mov     r8d, 0x3FFFFF                   /* no store slot: NG's object is no dictionary's */
    jmp     GAME_IMG_MAKE
8:  push    rbp                             /* the game's first 9 bytes, then on in the game */
    push    rbx
    mov     r10d, dword ptr [rip + GAME_TXD_COUNT]
    jmp     GAME_IMG_BACK
