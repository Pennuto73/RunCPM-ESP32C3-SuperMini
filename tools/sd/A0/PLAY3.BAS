10 REM PLAY3 - music strings on three voices (the emulated YM2149, channels
20 REM A-C) of the RunCPM ESP32-C3 port, in the style of MSX-BASIC's PLAY.
30 REM Each line of the music file starts with A:, B: or C: (no tag = A:).
40 REM Per voice: notes C D E F G A B, # or + (sharp), - (flat), a length
50 REM (1 2 4 8 16 ... any number: 12 = triplet eighth) and dots; R or P =
60 REM rest; On octave (4 = middle), < >; Ln default length; Tn tempo
70 REM (quarters per minute); Vn volume 0-15; Sn envelope shape 0-15 (the
80 REM notes then follow the envelope, until the next V); Mn envelope period.
90 REM Ports: 19h voice (80h hold, 81h go), 14h/15h Hz, 16h 1/100 s, 18h
100 REM volume; A0h/A1h PSG registers. The voices are fed in time order.
110 DEFINT I-N: DIM M$(3),P(3),O(3),L(3),T(3),Q!(3),DN(3),XI(3),X$(40)
120 FOR K=1 TO 3: O(K)=4: L(K)=4: T(K)=120: P(K)=1: NEXT
130 INPUT "Music file (Enter = the example)";F$
140 IF F$<>"" THEN FM=1: FOR K=1 TO 3: OPEN "I",#K,F$: NEXT: GOTO 170
150 NX=0
160 READ X$(NX): IF X$(NX)<>"*" THEN NX=NX+1: GOTO 160
170 OUT &H17,0: OUT &H19,&H80: HD=1: REM hold: the voices start together
180 FOR K=1 TO 3: OUT &H19,K: OUT &H18,12: NEXT
200 K=0: QM!=1E+30: FOR J=1 TO 3
210 IF DN(J)=0 THEN IF Q!(J)<QM! THEN K=J: QM!=Q!(J)
220 NEXT: IF K=0 THEN 800
230 IF HD THEN IF QM!>=300 THEN OUT &H19,&H81: HD=0
240 OUT &H19,K: GOSUB 1000
250 IF F<0 THEN DN(K)=1: GOTO 200
260 GOSUB 3000: GOTO 200
800 IF HD THEN OUT &H19,&H81
810 IF INP(&H17) THEN 810
820 IF FM THEN CLOSE
830 PRINT "End": END
1000 REM the next note or rest of voice K -> F Hz (-1 = the end), D! 1/100 s
1010 M$=M$(K): P=P(K): O=O(K)
1020 IF P>LEN(M$) THEN GOSUB 4000: IF F<0 THEN RETURN ELSE 1020
1030 C$=MID$(M$,P,1): P=P+1
1040 IF C$>="a" AND C$<="z" THEN C$=CHR$(ASC(C$)-32)
1050 IF C$=" " THEN 1020
1060 S=INSTR("C D EF G A B",C$)-1: IF S>=0 THEN 1150
1070 IF C$="R" OR C$="P" THEN S=-1: GOTO 1200
1080 IF C$="<" THEN O=O-1: GOTO 1020
1090 IF C$=">" THEN O=O+1: GOTO 1020
1100 IF INSTR("OLTVSM",C$)=0 THEN 1020
1110 GOSUB 2000: IF C$="O" THEN O=W: GOTO 1020
1120 IF C$="L" THEN IF W>0 THEN L(K)=W: GOTO 1020 ELSE 1020
1130 IF C$="T" THEN IF W>0 THEN T(K)=W: GOTO 1020 ELSE 1020
1140 GOSUB 5000: GOTO 1020
1150 IF P>LEN(M$) THEN 1200
1160 A$=MID$(M$,P,1)
1170 IF A$="#" OR A$="+" THEN S=S+1: P=P+1 ELSE IF A$="-" THEN S=S-1: P=P+1
1200 GOSUB 2000: IF W=0 THEN W=L(K)
1210 D!=24000!/T(K)/W: REM 1/100 s: a quarter is 6000/T
1220 IF P<=LEN(M$) THEN IF MID$(M$,P,1)="." THEN D!=D!*1.5: P=P+1: GOTO 1220
1230 IF S<0 THEN F=0 ELSE F=INT(440*2^((O*12+S-57)/12)+.5)
1240 M$(K)=M$: P(K)=P: O(K)=O: RETURN
2000 REM the number at P -> W (0 = none)
2010 W=0
2020 IF P>LEN(M$) THEN RETURN
2030 B$=MID$(M$,P,1): IF B$<"0" OR B$>"9" THEN RETURN
2040 W=W*10+VAL(B$): P=P+1: GOTO 2020
3000 REM queue F Hz on voice K: its running time Q! decides the length, so
3010 REM the voices never drift apart; a short gap after each note
3020 Q0=INT(Q!(K)+.5): Q!(K)=Q!(K)+D!: R=INT(Q!(K)+.5)-Q0: IF R<1 THEN RETURN
3030 G=0: IF F THEN IF R>=8 THEN G=3 ELSE IF R>=3 THEN G=1
3040 R=R-G
3050 IF INP(&H16)>=3 THEN 3070
3060 IF HD THEN OUT &H19,&H81: HD=0: OUT &H19,K: GOTO 3050 ELSE 3050
3070 OUT &H14,F MOD 256: OUT &H15,F\256
3080 IF R>255 THEN OUT &H16,255: R=R-255: GOTO 3050
3090 OUT &H16,R
3100 IF G THEN OUT &H14,0: OUT &H15,0: OUT &H16,G
3110 RETURN
4000 REM the next line of voice K -> M$, P=1 (F=-1: no more)
4010 F=0
4020 IF FM THEN IF EOF(K) THEN F=-1: RETURN ELSE LINE INPUT #K,M$: GOTO 4050
4030 IF XI(K)>=NX THEN F=-1: RETURN
4040 M$=X$(XI(K)): XI(K)=XI(K)+1
4050 TG=1: A$=LEFT$(M$,2)
4060 IF A$="B:" OR A$="b:" THEN TG=2 ELSE IF A$="C:" OR A$="c:" THEN TG=3
4070 IF TG<>K THEN 4020
4080 IF A$="A:" OR A$="a:" OR TG>1 THEN M$=MID$(M$,3)
4090 P=1: RETURN
5000 REM V, S, M on voice K (selected): volume, envelope shape, period
5010 IF C$="V" THEN OUT &H18,W AND 15: RETURN
5020 IF C$="S" THEN OUT &HA0,13: OUT &HA1,W AND 15: OUT &H18,16: RETURN
5030 OUT &HA0,11: OUT &HA1,W-256*INT(W/256): OUT &HA0,12: OUT &HA1,INT(W/256) AND 255
5040 RETURN
6000 REM Frere Jacques (traditional) as a canon on three voices
6010 DATA "A:T100 V13 O4 L4 C D E C C D E C E F G2 E F G2"
6020 DATA "A:L8 G A G F L4 E C L8 G A G F L4 E C C <G >C2 C <G >C2"
6030 DATA "B:T100 V11 O4 L4 R1 R1 C D E C C D E C E F G2 E F G2"
6040 DATA "B:L8 G A G F L4 E C L8 G A G F L4 E C C <G >C2 C <G >C2"
6050 DATA "C:T100 V11 O3 L4 R1 R1 R1 R1 C D E C C D E C E F G2 E F G2"
6060 DATA "C:L8 G A G F L4 E C L8 G A G F L4 E C C <G >C2 C <G >C2"
6070 DATA "*"
