import unittest
from PIL import Image
from monitor_preview import guide,render

class PreviewTests(unittest.TestCase):
    def test_geometry(self):
        for w,h in [(3840,2560),(5760,3840)]:
            self.assertEqual(guide(w,h,'16:9'),(0,h*5//64,w-1,h-h*5//64-1))
            self.assertEqual(guide(w,h,'9:16'),(w*5//16,0,w-w*5//16-1,h-1))
        with self.assertRaises(ValueError): guide(1920,1280,'0:1')
    def test_levels(self):
        for v,color in [(0,(68,28,130)),(255,(230,35,32))]:
            im=render(Image.new('RGB',(300,200),(v,v,v)))
            self.assertEqual(im.getpixel((1200,240)),color)
            self.assertEqual(im.getpixel((16,558+255-v)),(255,255,255))
    def test_rgb_and_hist(self):
        im=render(Image.new('RGB',(768,512),(255,0,0)))
        for c,y in enumerate([0,255,255]):
            self.assertEqual(im.getpixel((16+c*256,846+y))[c],255)
        self.assertEqual(im.getpixel((816+54*3,846)),(255,255,255))
        self.assertEqual(im.getpixel((816,1101)),(0,0,0))
    def test_thresholds(self):
        for v,color in [(8,(68,28,130)),(9,(36,74,200)),(235,(255,210,0)),(236,(230,35,32))]:
            im=render(Image.new('RGB',(300,200),(v,v,v)))
            self.assertEqual(im.getpixel((1200,240)),color)

if __name__=='__main__': unittest.main()
