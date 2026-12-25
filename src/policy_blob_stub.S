/* Leak-only (Gate 6b) stub: no SELinux policy embedded. rootloop_load_embedded_policy
 * sees clen < 32 and refuses safely. Replace with Y75 policy at the write stage. */
    .section .rodata
    .global policy_blob_start
    .global policy_blob_end
policy_blob_start:
    .byte 0
policy_blob_end:
