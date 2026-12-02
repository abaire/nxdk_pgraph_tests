; EXPP of v9.x (texcoord 0).
mov oPos, v0
expp r10, v9.x

; Shared epilogue, described in VertexShaderILUPrecisionTests. Encodes the lane of r10 selected by c[117] bit-exactly:
; oD0.rgb = the three bytes of the 23-bit mantissa, oD1 = (biased exponent, zero flag, sign flag). Only exact
; operations are used: the value is normalized to [1, 2) by power of two multiplies chosen with SGE / SLT, and the
; fractional parts used to split the mantissa into bytes are EXPP.y of non-negative values below 256.
; The 2^64 and 2^32 steps apply a 2^16 factor four times and twice, since 2^-64 - 1 and 2^-32 - 1 are not exactly
; representable.
mov r7, c[118]
dp4 r0.x, r10, c[117]
slt r6.z, r0.x, r7.y
max r0.x, r0.x, -r0.x
sge r6.y, r7.y, r0.x
mov r3.x, r7.y
sge r1.x, r0.x, c[100].x
mad r2.x, r1.x, c[100].y, r7.x
mul r0.x, r0.x, r2.x
mul r0.x, r0.x, r2.x
mul r0.x, r0.x, r2.x
mul r0.x, r0.x, r2.x
mad r3.x, r1.x, c[100].z, r3.x
sge r1.x, r0.x, c[101].x
mad r2.x, r1.x, c[101].y, r7.x
mul r0.x, r0.x, r2.x
mul r0.x, r0.x, r2.x
mad r3.x, r1.x, c[101].z, r3.x
sge r1.x, r0.x, c[102].x
mad r2.x, r1.x, c[102].y, r7.x
mul r0.x, r0.x, r2.x
mad r3.x, r1.x, c[102].z, r3.x
sge r1.x, r0.x, c[103].x
mad r2.x, r1.x, c[103].y, r7.x
mul r0.x, r0.x, r2.x
mad r3.x, r1.x, c[103].z, r3.x
sge r1.x, r0.x, c[104].x
mad r2.x, r1.x, c[104].y, r7.x
mul r0.x, r0.x, r2.x
mad r3.x, r1.x, c[104].z, r3.x
sge r1.x, r0.x, c[105].x
mad r2.x, r1.x, c[105].y, r7.x
mul r0.x, r0.x, r2.x
mad r3.x, r1.x, c[105].z, r3.x
sge r1.x, r0.x, c[106].x
mad r2.x, r1.x, c[106].y, r7.x
mul r0.x, r0.x, r2.x
mad r3.x, r1.x, c[106].z, r3.x
slt r1.x, r0.x, c[107].x
mad r2.x, r1.x, c[107].y, r7.x
mul r0.x, r0.x, r2.x
mul r0.x, r0.x, r2.x
mul r0.x, r0.x, r2.x
mul r0.x, r0.x, r2.x
mad r3.x, r1.x, c[107].z, r3.x
slt r1.x, r0.x, c[108].x
mad r2.x, r1.x, c[108].y, r7.x
mul r0.x, r0.x, r2.x
mul r0.x, r0.x, r2.x
mad r3.x, r1.x, c[108].z, r3.x
slt r1.x, r0.x, c[109].x
mad r2.x, r1.x, c[109].y, r7.x
mul r0.x, r0.x, r2.x
mad r3.x, r1.x, c[109].z, r3.x
slt r1.x, r0.x, c[110].x
mad r2.x, r1.x, c[110].y, r7.x
mul r0.x, r0.x, r2.x
mad r3.x, r1.x, c[110].z, r3.x
slt r1.x, r0.x, c[111].x
mad r2.x, r1.x, c[111].y, r7.x
mul r0.x, r0.x, r2.x
mad r3.x, r1.x, c[111].z, r3.x
slt r1.x, r0.x, c[112].x
mad r2.x, r1.x, c[112].y, r7.x
mul r0.x, r0.x, r2.x
mad r3.x, r1.x, c[112].z, r3.x
slt r1.x, r0.x, c[113].x
mad r2.x, r1.x, c[113].y, r7.x
mul r0.x, r0.x, r2.x
mad r3.x, r1.x, c[113].z, r3.x
add r4.x, r0.x, -r7.x
mul r4.x, r4.x, c[114].x
mul r5.x, r4.x, c[114].y
expp r9, r5.x
mov r5.y, r9.y
add r5.x, r5.x, -r5.y
mul r5.y, r5.y, c[114].z
expp r9, r5.y
mov r5.z, r9.y
add r5.y, r5.y, -r5.z
mul r5.z, r5.z, c[114].z
add r5.xyz, r5.xyz, c[115].xyz
mul oD0.xyz, r5.xyz, c[116].xyz
mov oD0.w, r7.x
add r6.x, r3.x, c[115].w
mul r6.x, r6.x, c[116].x
mov oD1.xyz, r6.xyz
mov oD1.w, r7.x
