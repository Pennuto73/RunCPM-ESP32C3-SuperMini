10 REM PLAY - music strings on the speaker of the RunCPM ESP32-C3 port
20 REM Notes C D E F G A B, then # or + (sharp) or - (flat), a length
30 REM (1 2 4 8 16 ...) and dots. R or P = rest. On = octave (4 = middle),
40 REM < > = octave down / up, Ln = default length, Tn = tempo (quarters per
50 REM minute), Vn = volume 0-255. Example: T120 L4 O4 E E F G G F E D
60 REM The music from a text file (any number of lines) or from the DATA
70 REM lines at the end. Ports: 14h/15h Hz, 16h 1/100 s, 18h volume.
80 DEFINT I-N: O=4: L=4: T=120
90 INPUT "Music file (Enter = the example)";F$
100 IF F$="" THEN 200
110 OPEN "I",#1,F$
120 IF EOF(1) THEN CLOSE #1: GOTO 900
130 LINE INPUT #1,M$: GOSUB 1000: GOTO 120
200 READ M$: IF M$="*" THEN 900
210 GOSUB 1000: GOTO 200
900 PRINT "End": END
1000 REM play the string M$
1010 P=1
1020 IF P>LEN(M$) THEN RETURN
1030 C$=MID$(M$,P,1): P=P+1
1040 IF C$>="a" AND C$<="z" THEN C$=CHR$(ASC(C$)-32)
1050 IF C$="O" THEN GOSUB 2000: O=N: GOTO 1020
1060 IF C$="L" THEN GOSUB 2000: IF N>0 THEN L=N: GOTO 1020 ELSE 1020
1070 IF C$="T" THEN GOSUB 2000: IF N>0 THEN T=N: GOTO 1020 ELSE 1020
1080 IF C$="V" THEN GOSUB 2000: OUT &H18,N AND 255: GOTO 1020
1090 IF C$="<" THEN O=O-1: GOTO 1020
1100 IF C$=">" THEN O=O+1: GOTO 1020
1110 IF C$="R" OR C$="P" THEN S=-1: GOTO 1200
1120 IF C$=" " THEN 1020
1130 S=INSTR("C D EF G A B",C$)-1: IF S<0 THEN 1020
1140 IF P>LEN(M$) THEN 1200
1150 A$=MID$(M$,P,1)
1160 IF A$="#" OR A$="+" THEN S=S+1: P=P+1 ELSE IF A$="-" THEN S=S-1: P=P+1
1200 GOSUB 2000: IF N=0 THEN N=L
1210 D!=24000!/T/N: REM 1/100 s: a quarter is 6000/T
1220 IF P<=LEN(M$) THEN IF MID$(M$,P,1)="." THEN D!=D!*1.5: P=P+1: GOTO 1220
1230 IF S<0 THEN F=0 ELSE F=INT(440*2^((O*12+S-57)/12)+.5)
1240 GOSUB 3000: GOTO 1020
2000 REM the number at P -> N (0 = none)
2010 N=0
2020 IF P>LEN(M$) THEN RETURN
2030 B$=MID$(M$,P,1): IF B$<"0" OR B$>"9" THEN RETURN
2040 N=N*10+VAL(B$): P=P+1: GOTO 2020
3000 REM queue F Hz for D! hundredths of a second, with a short gap
3010 G=3: IF F=0 THEN G=0
3020 R=INT(D!+.5)-G: IF R<1 THEN R=1
3030 IF INP(&H16)<3 THEN 3030
3040 OUT &H14,F MOD 256: OUT &H15,F\256
3050 IF R>255 THEN OUT &H16,255: R=R-255: GOTO 3030
3060 OUT &H16,R
3070 IF G THEN OUT &H14,0: OUT &H15,0: OUT &H16,G
3080 RETURN
5000 REM Beethoven, Ode to Joy (public domain)
5010 DATA "T120 L4 O4 E E F G G F E D C C D E E. D8 D2"
5020 DATA "E E F G G F E D C C D E D. C8 C2"
5030 DATA "*"
