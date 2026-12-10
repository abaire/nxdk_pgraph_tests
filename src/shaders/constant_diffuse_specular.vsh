; A vertex shader that passes through the position and outputs constant values in oDiffuse and oSpecular. The vertex
; diffuse and specular attributes are ignored.

; The oDiffuse constant.
#diffuse vector 96
; The oSpecular constant.
#specular vector 97

mov oPos, iPos
mov oDiffuse, #diffuse
mov oSpecular, #specular
