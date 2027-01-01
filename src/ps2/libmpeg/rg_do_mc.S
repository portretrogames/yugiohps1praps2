// SPDX-License-Identifier: MIT
// _rg_do_mc(_MPEGMotion*): o _MPEG_do_mc da libmpeg do PS2SDK com a posição da cor separada da do brilho.
// Chama as rotinas MC_Luma e MC_Chroma do SDK, que recebem os dados nestes registradores:
//   $5 origem, $6 destino, $7 x, $11 passo entre linhas, $3 linhas no 1º macrobloco, $1 linhas no de baixo
// m_X e m_Y: bits 0 a 3 = posição do brilho; bit 8 = somar 1 à posição da cor (ver _mpeg12_get_ref).
    .set noreorder
    .set noat
    .text
    .align 3
    .globl _rg_do_mc
    .ent _rg_do_mc
_rg_do_mc:
    addiu $29, $29, -16
    sd    $31, 0($29)
    // brilho: igual ao do SDK
    lw    $5, 0($4)          // m_pSrc
    lw    $6, 4($4)          // m_pDstY
    lw    $7, 12($4)         // m_X
    lw    $8, 16($4)         // m_Y
    lw    $9, 20($4)         // m_H
    lw    $10, 24($4)        // m_fInt
    lw    $12, 28($4)        // m_Field
    lw    $13, 32($4)        // MC_Luma
    andi  $7, $7, 15
    andi  $8, $8, 15
    subu  $8, $8, $12
    sll   $12, $12, 4
    addu  $5, $5, $12
    li    $2, 16
    subu  $3, $2, $8
    sllv  $11, $2, $10
    srlv  $3, $3, $10
    sll   $1, $8, 4
    addu  $5, $5, $1
    jalr  $13
    subu  $1, $9, $3
    // cor
    lw    $5, 0($4)
    lw    $6, 8($4)          // m_pDstCbCr
    lw    $7, 12($4)
    lw    $8, 16($4)
    lw    $9, 20($4)
    lw    $10, 24($4)
    lw    $12, 28($4)
    lw    $13, 36($4)        // MC_Chroma
    srl   $2, $7, 8
    andi  $7, $7, 15
    srl   $7, $7, 1
    addu  $7, $7, $2         // x: 0 a 8 (os dois macroblocos lado a lado têm 16 pontos de cor)
    srl   $2, $8, 8
    andi  $8, $8, 15
    subu  $8, $8, $12
    srl   $8, $8, 1
    srlv  $8, $8, $10
    addu  $8, $8, $2
    sllv  $8, $8, $10        // y: 0 a 8
    sll   $12, $12, 3
    addu  $5, $5, $12
    addiu $5, $5, 256
    srl   $9, $9, 1
    slti  $2, $8, 8
    bnez  $2, 1f
    nop
    addiu $5, $5, 768        // a cor começa no macrobloco de baixo
    addiu $8, $8, -8
1:
    li    $2, 8
    subu  $3, $2, $8
    sllv  $11, $2, $10
    srlv  $3, $3, $10
    sll   $1, $8, 3
    addu  $5, $5, $1
    ld    $31, 0($29)
    subu  $1, $9, $3
    jr    $13
    addiu $29, $29, 16
    .end _rg_do_mc

// _rg_put_chroma_XY: cor com meio ponto em x e em y. A do SDK troca o deslocamento (mtsab) cedo demais e lê a
// 1ª linha sempre em x = 1, e não no x do vetor. Mesmos registradores da do SDK.
    .macro LINHA cb, cr, t1, t2
    ld     \cb, 0($5)
    ld     \t1, 384($5)
    ld     \cr, 64($5)
    ld     \t2, 448($5)
    pcpyld \cb, \t1, \cb
    pcpyld \cr, \t2, \cr
    mtsab  $7, 0
    qfsrv  \cb, \cb, \cb
    qfsrv  \cr, \cr, \cr
    mtsab  $0, 1
    qfsrv  \t1, \cb, \cb
    qfsrv  \t2, \cr, \cr
    pextlb \cb, $0, \cb
    pextlb \cr, $0, \cr
    pextlb \t1, $0, \t1
    pextlb \t2, $0, \t2
    paddh  \cb, \cb, \t1
    paddh  \cr, \cr, \t2
    addu   $5, $5, $11
    addiu  $3, $3, -1
    .endm

    .align 3
    .globl _rg_put_chroma_XY
    .ent _rg_put_chroma_XY
_rg_put_chroma_XY:
    pnor   $25, $0, $0
    psrlh  $25, $25, 15
    psllh  $25, $25, 1       // 2 em cada meia palavra (arredondamento da soma de 4)
    LINHA  $8, $9, $14, $15
    beqz   $3, 3f
    addiu  $1, $1, 1         // uma linha a mais que as 8: a de baixo da última
2:
    LINHA  $12, $13, $14, $15
    paddh  $8, $8, $12
    paddh  $9, $9, $13
    paddh  $8, $8, $25
    paddh  $9, $9, $25
    psrlh  $8, $8, 2
    psrlh  $9, $9, 2
    sq     $8, 0($6)
    sq     $9, 128($6)
    por    $8, $0, $12
    por    $9, $0, $13
    bgtz   $3, 2b
    addiu  $6, $6, 16
3:
    addu   $3, $0, $1        // o resto no macrobloco de baixo
    addiu  $5, $5, 704
    bgtzl  $3, 2b
    addu   $1, $0, $0
    jr     $31
    nop
    .end _rg_put_chroma_XY
