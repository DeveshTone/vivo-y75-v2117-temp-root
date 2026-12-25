/* SPDX-License-Identifier: AGPL-3.0-only */
/* 内嵌的 SELinux 策略（含 ksu 域，gzip 压缩；运行时解压） */
    .section .rodata
    .balign 16
    .global policy_blob_start
    .global policy_blob_end
policy_blob_start:
    .incbin "policy/policy_ksu.bin.gz"
policy_blob_end:
