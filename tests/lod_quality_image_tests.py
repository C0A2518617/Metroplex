import sys
import unittest
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'scripts'))
from lod_quality import compare, read_bmp, BmpPixels
from compile_lod_assets import certificate_limit, POLICY


class Quality(unittest.TestCase):
    def test_identical_and_empty(self):
        image = (2, 2, [(10,20,30)]*4)
        self.assertTrue(compare(image,image,image)[0]['passed'])

    def test_background_must_not_dilute_missing_prop(self):
        bg=(100,100,[(0,0,0)]*10000)
        pixels=bg[2].copy();pixels[5050]=(50,50,50)
        result,_=compare((100,100,pixels),bg,bg)
        self.assertFalse(result['passed'])
        self.assertEqual(result['maximum_rgb'],50)
        self.assertEqual(result['foreground_pixels'],1)

    def test_temporal_error_is_measured_against_matching_reference(self):
        bg=(1,1,[(0,0,0)])
        source=(1,1,[(100,100,100)])
        _,error=compare(source,(1,1,[(103,103,103)]),bg)
        result,_=compare(source,(1,1,[(97,97,97)]),bg,previous_error=error)
        self.assertEqual(result['temporal_p99'],6)
        self.assertFalse(result['passed'])

    def test_reject_mismatched_size(self):
        with self.assertRaises(ValueError):
            compare((1,1,[(0,0,0)]),(2,1,[(0,0,0)]*2),(1,1,[(0,0,0)]))

    def test_no_certificate_from_empty_or_incomplete_matrix(self):
        self.assertEqual(certificate_limit([]),0)
        rows=[]
        views=len(POLICY['yaw'])*len(POLICY['pitch'])*len(POLICY['hour'])*len(POLICY['projection'])*len(POLICY['culling'])*len(POLICY['fade_distance'])
        for ppm in POLICY['scales']:
            for view in range(views):
                for phase in range(len(POLICY['phases'])):
                    rows.append(dict(ppm=ppm,view=view,phase=phase,passed=True,source_contrast_mass=0))
        self.assertEqual(certificate_limit(rows),0)
        for row in rows:row['source_contrast_mass']=1
        self.assertEqual(certificate_limit(rows),max(POLICY['scales']))
        rows[0]['passed']=False
        self.assertEqual(certificate_limit(rows),0)

    def test_missing_thin_wire_changes_occupied_pixel_count(self):
        bg=(2,1,[(10,10,10)]*2)
        source=(2,1,[(11,11,11)]*2)
        result,_=compare(source,bg,bg)
        self.assertEqual(result['occupied_pixels_change'],2)
        self.assertFalse(result['passed'])

    def test_lazy_row_path_matches_complete_pixel_comparison(self):
        empty=BmpPixels(bytes([10,20,30,255])*16,4,4,0,16,4,True)
        source=bytearray(empty.data);source[20:23]=bytes([40,50,60])
        candidate=bytearray(source);candidate[22]=59;candidate[48:51]=bytes([11,21,31])
        images=[(4,4,BmpPixels(data,4,4,0,16,4,True)) for data in (bytes(source),bytes(candidate),empty.data)]
        lazy,error=compare(*images)
        plain,plain_error=compare(*[(w,h,list(p)) for w,h,p in images])
        self.assertEqual(lazy,plain);self.assertEqual(error,plain_error)


if __name__=='__main__':unittest.main()
