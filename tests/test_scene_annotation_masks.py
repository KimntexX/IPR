"""Pixel-level contracts for annotation aids; no photos or learned models."""
from collections import deque
import unittest
import numpy as np
from scene_annotation_masks import connected_to_seeds,branch_silhouette,extend_dark_fringe,boundary_band
from refine_visual_annotations import with_occlusions,fine_mask


class SceneMaskTests(unittest.TestCase):
    def test_scanline_connectivity_matches_independent_pixel_graph(self):
        rng=np.random.default_rng(7)
        for _ in range(12):
            candidate=rng.random((17,23))<.42;seeds=(rng.random((17,23))<.04)&candidate
            expected=seeds.copy();queue=deque(map(tuple,np.argwhere(seeds)))
            while queue:
                y,x=queue.popleft()
                for dy in (-1,0,1):
                    for dx in (-1,0,1):
                        yy,xx=y+dy,x+dx
                        if 0<=yy<17 and 0<=xx<23 and candidate[yy,xx] and not expected[yy,xx]:
                            expected[yy,xx]=True;queue.append((yy,xx))
            np.testing.assert_array_equal(connected_to_seeds(candidate,seeds),expected)

    def test_diagonal_connection_empty_seeds_and_invalid_planes(self):
        a=np.eye(6,dtype=bool);seeds=np.zeros_like(a);seeds[0,0]=True
        np.testing.assert_array_equal(connected_to_seeds(a,seeds),a)
        self.assertFalse(connected_to_seeds(a,np.zeros_like(a)).any())
        with self.assertRaises(ValueError):connected_to_seeds(a.astype(np.uint8),seeds)

    def test_branches_preserve_sky_holes_and_roi_exclusion(self):
        rgb=np.full((70,80,3),100,np.uint8);rgb[:,20:24]=4;rgb[35:39,20:60]=4
        rgb[2:5,72:76]=0;roi=np.zeros((70,80),bool);roi[:,10:65]=True
        p={'reference_radius_px':5,'reference_blur_px':3,'absolute_strong':12,'absolute_weak':22,
           'strong_ratio':.55,'weak_ratio':.88,'strong_delta':8,'weak_delta':3,'seed_max':10}
        a=branch_silhouette(rgb,roi,p)
        self.assertEqual(a[20,21],255);self.assertEqual(a[36,50],255)
        self.assertEqual(a[20,50],0);self.assertEqual(a[3,74],0)
        with self.assertRaises(ValueError):branch_silhouette(rgb,np.zeros_like(roi),p)

    def test_dark_fringe_adds_only_connected_dark_pixels_and_marks_weak(self):
        rgb=np.full((20,20,3),200,np.uint8);rgb[8:11,2:9]=30;rgb[8:11,9:11]=80;rgb[2:4,15:17]=30
        mask=np.zeros((20,20),np.uint8);mask[8:11,2:4]=255
        a=extend_dark_fringe(mask.copy(),rgb,np.ones((20,20),bool),{'strong_max_rgb':52,'weak_max_rgb':88})
        self.assertEqual(a[9,7],255);self.assertEqual(a[9,9],128);self.assertEqual(a[2,15],0)

    def test_fringe_replacement_removes_old_false_foreground_without_touching_outside(self):
        rgb=np.full((20,20,3),180,np.uint8);rgb[:,5:10]=30;rgb[:,10:12]=80
        mask=np.zeros((20,20),np.uint8);mask[:,5:16]=255;mask[0,0]=255
        roi=np.zeros((20,20),bool);roi[:,3:18]=True
        a=extend_dark_fringe(mask,rgb,roi,{'strong_max_rgb':52,'weak_max_rgb':88,'replace_inside_roi':True})
        self.assertEqual(a[10,7],255);self.assertEqual(a[10,10],128)
        self.assertEqual(a[10,14],0);self.assertEqual(a[0,0],255)

    def test_integral_band_matches_binary_neighborhood_extrema(self):
        from refine_visual_annotations import local_extrema
        rng=np.random.default_rng(23);mask=np.where(rng.random((20,25))>.7,255,0).astype(np.uint8)
        for radius in (1,3,11):
            lo,hi=local_extrema(mask,radius)
            np.testing.assert_array_equal(boundary_band(mask,radius),lo!=hi)
        self.assertFalse(boundary_band(np.full((30,30),255,np.uint8),8).any())
        with self.assertRaises(ValueError):boundary_band(mask,0)

    def test_neutral_hair_fringe_does_not_admit_connected_red_wood(self):
        rgb=np.full((20,20,3),200,np.uint8);rgb[8:12,2:8]=[90,70,50];rgb[8:12,8:12]=[90,35,10]
        mask=np.zeros((20,20),np.uint8);mask[8:12,2:4]=255
        p={'strong_max_rgb':120,'weak_max_rgb':155,'strong_rg_max':28,'strong_gb_max':28,
           'weak_rg_max':40,'weak_gb_max':35}
        a=extend_dark_fringe(mask,rgb,np.ones((20,20),bool),p)
        self.assertEqual(a[9,6],255);self.assertEqual(a[9,9],0)

    def test_complement_keeps_unknowns_and_detects_cycles(self):
        tree={'object_id':'tree','case_id':'p','native_size':[50,50],
              'polygons':[[[0,0],[.4,0],[.4,1],[0,1]]]}
        sky={'object_id':'sky','case_id':'p','native_size':[50,50],'complement_of':'tree'}
        a=with_occlusions(tree,{'tree':tree});b=with_occlusions(sky,{'tree':tree,'sky':sky})
        np.testing.assert_array_equal(b,np.where(a==128,128,255-a))
        with self.assertRaisesRegex(ValueError,'Cyclic'):
            with_occlusions(sky,{'tree':{**tree,'complement_of':'sky'},'sky':sky})

    def test_fixed_mask_dependency_hash_and_native_labels_are_checked(self):
        import tempfile
        from pathlib import Path
        from PIL import Image
        from click_segmentation import sha256
        with tempfile.TemporaryDirectory() as directory:
            path=Path(directory)/'mask.png';Image.new('L',(20,20),128).save(path)
            spec={'object_id':'fixed','case_id':'p','native_size':[20,20],
                  'existing_mask':{'path':str(path),'sha256':sha256(path)}}
            self.assertTrue(np.all(with_occlusions(spec,{})==128))
            path.write_bytes(b'changed')
            with self.assertRaisesRegex(ValueError,'changed'):with_occlusions(spec,{})

    def test_rope_is_excluded_before_boundary_uncertainty(self):
        spec={'native_size':[100,100],'polygons':[[[0,0],[1,0],[1,1],[0,1]]],
              'background_strokes':[{'points':[[.5,0],[.5,1]],'width_px':7}],'uncertainty_px':1}
        a=fine_mask(spec)
        self.assertEqual(a[50,50],0);self.assertEqual(a[50,47],128);self.assertEqual(a[50,30],255)

    def test_explicit_exclusion_cannot_be_refilled_by_dark_extension(self):
        spec={'native_size':[50,50],'polygons':[[[0,0],[1,0],[1,1],[0,1]]],
              'holes':[[[.4,.4],[.6,.4],[.6,.6],[.4,.6]]],
              'dark_fringe':[{'polygons':[[[0,0],[1,0],[1,1],[0,1]]],
                 'parameters':{'strong_max_rgb':100,'weak_max_rgb':120}}],'uncertainty_px':1}
        a=fine_mask(spec,np.full((50,50,3),30,np.uint8))
        self.assertEqual(a[25,25],0);self.assertEqual(a[10,10],255)


if __name__=='__main__':unittest.main()
