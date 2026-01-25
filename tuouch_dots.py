from machine import Pin, SPI
from ili9341 import Display, color565
from xglcd_font import XglcdFont
from xpt2046 import Touch
import utime
import ili9341
spiMSP     = SPI(0, baudrate=40000000, sck=Pin(6), mosi=Pin(7))
display = Display(spiMSP, dc=Pin(15), cs=Pin(13), rst=Pin(14))
font    = XglcdFont("fonts/Unispace12x24.c", 12, 24)
#spiXPT = SPI(1, baudrate=100000,sck=Pin(10), mosi=Pin(11), miso=Pin(8))
def createXPT(touch_handler):
    #global spiXPT
    spiXPT = SPI(1, baudrate=100000,sck=Pin(10), mosi=Pin(11), miso=Pin(8))
    xpt = Touch(spiXPT, cs=Pin(12), int_pin=Pin(0),int_handler=touch_handler)
    return xpt
print(SPI(0))
print(SPI(1))
a1=0
def xpt_touch(x, y):
    global a1
    x1=abs(230-x)
    y1=abs(15-y)
    #print(x1,y1,a1)
    if 178<x1<213 and 285 < y1:
        a1=2
    elif 135< x1 <170 and 285 <y1:
        a1=1
    elif 88< x1 <125 and 285 <y1:
        a1=0
    if  x1 <70  and 280 < y1 :
        display.clear()
        display.fill_rectangle(5, 280, 80, 40, color565(128, 200, 255))
        display.draw_text(14, 290, "clear", font,color565(200, 100, 25))
        display.fill_rectangle(90, 280, 40, 40, color565(0, 255, 0))
        display.fill_rectangle(134, 280, 40, 40, color565(214,17,17))
        display.fill_rectangle(178, 280, 40, 40, color565(0,0,255))
    elif a1 == 2:
        display.fill_circle(x1, y1, 2,color565(0, 0, 255))
    elif a1 == 1:
        display.fill_circle(x1, y1, 2,color565(214, 17, 17))
    else:
        display.fill_circle(x1, y1, 2,color565(0, 255, 0))
display.draw_text(5, 10, ili9341.implementation.name,font,
                  color565(0, 0, 200))
display.fill_rectangle(5, 280, 80, 40, color565(128, 200, 255))
display.fill_rectangle(90, 280, 40, 40, color565(0, 255, 0))
display.fill_rectangle(134, 280, 40, 40, color565(214, 20, 20))
display.fill_rectangle(178, 280, 40, 40, color565(0,0,255))
display.draw_text(14, 288, "clear", font,color565(200, 100, 25))
while True:
    createXPT(xpt_touch)
print("end")