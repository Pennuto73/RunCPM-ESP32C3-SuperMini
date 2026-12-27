10 REM MELODY - a tune on the speaker of the RunCPM ESP32-C3 port
20 REM DATA: frequency in Hz (0 = pause), duration in 1/100 s; -1 ends
30 REM Ports: 14h/15h frequency, 16h duration (and free places), 17h stop
40 READ F,D: IF F<0 THEN 100
50 IF INP(&H16)<2 THEN 50: REM wait for two free places in the queue
60 OUT &H14,F MOD 256: OUT &H15,F\256
70 OUT &H16,D-3: OUT &H14,0: OUT &H15,0: OUT &H16,3: REM note, short gap
80 GOTO 40
100 PRINT "Frere Jacques": END
200 DATA 262,30,294,30,330,30,262,30,262,30,294,30,330,30,262,30
210 DATA 330,30,349,30,392,60,330,30,349,30,392,60
220 DATA 392,15,440,15,392,15,349,15,330,30,262,30
230 DATA 392,15,440,15,392,15,349,15,330,30,262,30
240 DATA 262,30,196,30,262,60,262,30,196,30,262,60
250 DATA -1,0
