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
led = Pin(25, Pin.OUT)

def xpt_touch(x, y):
    x1=abs(230-x)
    y1=abs(15-y)
#下記のprint座標確認のためです
    print(x1,y1)
    if 120<x1<200 and 285 < y1:
       led.value(1)
#       print('LED_ON')
    elif 26< x1 <115 and 285 <y1:
       led.value(0)
#       print('LED_OFF')

led.value(1)
display.draw_text(5, 10, ili9341.implementation.name,font,color565(0, 0, 200))
display.fill_rectangle(125, 280, 90, 40, color565(128, 200, 255))
display.draw_text(133, 290, "led-on", font,color565(200, 100, 25))
display.fill_rectangle(20, 280, 95, 40, color565(0, 255, 0))
display.draw_text(25, 290, "led-off", font,color565(200, 100, 25))
led.value(0)

while True:
    xptTouch = createXPT(xpt_touch)