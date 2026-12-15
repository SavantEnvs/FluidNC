#<a> = 1
#<b> = 2
(print, #<a>)
(print, #<b>)
#<c> = [#<a>+#<b>]
(print, #<c>)
o100 if [#<c> EQ 3]
(print, c is 3 - pass)
o100 else
(print, c is not 3 - fail)
o100 endif
