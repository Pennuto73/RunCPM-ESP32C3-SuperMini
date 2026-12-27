10 REM GPIO - the user GPIOs of the RunCPM ESP32-C3 port
20 REM Port 1Ah: GPIO8 (the blue LED, active low): OUT 0/1 = low/high (the
30 REM   disk activity still blinks it); IN bit 0 = level, bit 1 = disk LED.
40 REM Port 1Bh: GPIO3 mode: 0 input, 1 pull-up, 2 pull-down, 3 output,
50 REM   4 analog 0-4095, 5 analog millivolts. Port 1Ch: level (OUT/IN);
60 REM   analog: IN 1Ch = low byte of a new reading, IN 1Dh = high byte.
70 PRINT "GPIO8: the LED blinks 5 times"
80 FOR I=1 TO 5: OUT &H1A,0: GOSUB 500: OUT &H1A,1: GOSUB 500: NEXT
90 PRINT "GPIO8 high, the LED off (port 1Ah reads";INP(&H1A);")"
100 OUT &H1B,1: PRINT "GPIO3 input with pull-up: level";INP(&H1C)
110 OUT &H1B,5: GOSUB 600: PRINT "GPIO3 analog:";A;"mV"
120 OUT &H1B,4: GOSUB 600: PRINT "GPIO3 analog:";A;"of 4095"
130 OUT &H1B,0: PRINT "GPIO3 left as an input (no pull-up)"
140 END
500 FOR J=1 TO 300: NEXT: RETURN: REM a short wait
600 A=INP(&H1C): A=A+256*INP(&H1D): RETURN: REM low byte first
