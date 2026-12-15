o100 sub
G1 X[#1*2] F600
o100 endsub
o100 call [3]
#<v>=[sin[30]+cos[60]*sqrt[4]]
o200 if [#<v> GT 1]
G0 Y#<v>
o200 else
G0 Z-1
o200 endif
o300 while [#<v> LT 5]
#<v>=[#<v>+1]
o300 endwhile
G2 X10 Y0 I5 J0 F500
G38.2 Z-5 F100
G10 L2 P1 X1
M62 P0
M67 E0 Q50
(print, value=#<v>)
