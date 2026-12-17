"""Tests of strip recognition, frame pairing and rejection of invalid captures."""
import json
from pathlib import Path
import tempfile
import unittest

from measure import measure, percentile, state, root


def strip(left=0,right=0,noise=0):
    data=bytearray([noise,noise,noise,255]*2400)
    for column,red in ((78,left),(522,right)):
        for y in range(4):
            for x in range(40):
                j=(600*y+column-20+x)*4
                data[j:j+4]=bytes([40,35,198,255] if x+40*y<red else [110,91,70,255])
    return data


class Pairing(unittest.TestCase):
    def test_mask(self):
        self.assertEqual(state(strip(144,0,200)),0)
        self.assertEqual(state(strip(143,0)),-2)
        self.assertEqual(state(strip(160,160)),-2)
        self.assertEqual(state(strip(0,160,250)),1)
        self.assertEqual(state(strip(0,0,25)),-1)
        with self.assertRaises(ValueError):
            state(strip()[:-1])

    def test_quantile(self):
        self.assertEqual(percentile([1,2,4,3],.5),2)
        self.assertEqual(percentile([],.99),'N/A')

    def fixture(self,actual=0,accumulated=1,time=.75,show=True):
        temp=tempfile.TemporaryDirectory(dir=root)
        self.addCleanup(temp.cleanup)
        folder=Path(temp.name)
        (folder/'complete').touch()
        (folder/'clock.txt').write_text('0')
        (folder/'parameters.json').write_text(json.dumps(dict(count=1)))
        (folder/'events.csv').write_text(f'i,expected,x,y,start,returned\n0,0,738,501,{time},0.755\n')
        (folder/'launch.log').write_text('Vulkan 1920, 1080\n'
            f'r12pick 0.751 1 {actual} 0 0 0 .1 .2 .5 -16 0 64 0\n'
            'r12frame 0.757 2 0 0 1 0 0 0 1.3 1.1 .25 .45 .1 0 0 1024\n')
        (folder/'display.csv').write_text('present_ms,accumulated\n742,1\n756,1\n765,'+str(accumulated)+'\n')
        (folder/'display.csv.bgra').write_bytes(strip()+strip(noise=99)+strip(160 if show else 0))
        return folder

    def test_pairs_target_only(self):
        row=measure(self.fixture())[0]
        self.assertEqual(row['highlight_ms'],15.)
        self.assertEqual(row['display_frame'],2)
        self.assertEqual(row['status'],'paired')
        for case,reason in [(dict(actual=-1),'miss'),(dict(actual=2),'wrong'),
                            (dict(show=False),'timeout'),(dict(accumulated=2),'unpaired')]:
            row=measure(self.fixture(**case))[0]
            self.assertEqual(row['status'],reason)
            self.assertEqual(row['highlight_ms'],'N/A')

    def test_rejects_late_or_short_record(self):
        with self.assertRaises(ValueError):
            measure(self.fixture(time=.765))
        folder=self.fixture()
        (folder/'display.csv.bgra').write_bytes(strip())
        with self.assertRaises(ValueError):
            measure(folder)


if __name__=='__main__':
    unittest.main()
