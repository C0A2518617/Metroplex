"""Detail acceptance cannot pass with missing regions or changed evidence."""
import importlib.util
import copy
import io
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch
from PIL import Image

spec = importlib.util.spec_from_file_location('detail_loop_test', Path(__file__).resolve().parents[1]/'tools/visual_review/building_loop.py')
loop = importlib.util.module_from_spec(spec)
spec.loader.exec_module(loop)


class DetailTests(unittest.TestCase):
    def result(self):
        return dict(loop.detail.JUDGE, ok=True, gate={'passed':True,'advance':True}, evaluation={
            'verdict':'pass','comparable':True,
            'criteria':[{'id':x,'status':'pass'} for x in loop.CRITERIA],
            'regions':[{'id':x,'status':'pass'} for x in loop.detail.REGIONS]})

    def test_regions_are_mandatory_and_fail_closed(self):
        result=self.result()
        self.assertTrue(loop.detail.approved(result,loop.CRITERIA))
        result['evaluation']['regions'][1]['status']='revise'
        self.assertFalse(loop.detail.approved(result,loop.CRITERIA))
        result=self.result();result['evaluation']['regions'].pop()
        self.assertFalse(loop.detail.approved(result,loop.CRITERIA))
        result=self.result();result['evaluation']['regions'][1]['id']='rooftop'
        self.assertFalse(loop.detail.approved(result,loop.CRITERIA))
        result=self.result();result['judge_policy']=loop.JUDGE['judge_policy']
        self.assertFalse(loop.detail.approved(result,loop.CRITERIA))

    def test_crops_preserve_pixels_and_detect_tampering(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp);current=root/'current.png';target=root/'target.png'
            Image.new('RGB',(200,100),(20,40,60)).save(current)
            Image.new('RGB',(100,200),(60,40,20)).save(target)
            profile={'version':1,'regions':{x:{'current':[.1,.1,.9,.9],'reference':[.2,.2,.8,.8]} for x in loop.detail.REGIONS}}
            loop.save(root/'profile.json',profile)
            record=loop.detail.evidence(current,target,root/'profile.json',root/'evidence',loop.digest)
            self.assertEqual(len(record['images']),12)
            crop=Image.open(root/'evidence/current-atrium.png')
            self.assertEqual(crop.size,(160,80));self.assertEqual(crop.getpixel((0,0)),(20,40,60));crop.close()
            sources={'current':current,'reference':target}
            loop.detail.verify_evidence(record,root/'profile.json',loop.digest,sources)
            Image.new('RGB',(160,80),(0,0,0)).save(root/'evidence/current-atrium.png')
            with self.assertRaises(ValueError):loop.detail.verify_evidence(record,root/'profile.json',loop.digest,sources)

    def test_profile_rejects_outside_or_missing_regions(self):
        p={'version':1,'regions':{x:{'current':[0,0,1,1],'reference':[0,0,1,1]} for x in loop.detail.REGIONS}}
        p['regions']['atrium']['current']=[-.1,0,1,1]
        with self.assertRaises(ValueError):loop.detail.validate_profile(p)

    def test_detail_timeout_uses_judge_health_budget(self):
        health={'judge_recommended_timeout_seconds':330,'target_recommended_timeout_seconds':270}
        with patch.object(loop,'urlopen',return_value=io.BytesIO(json.dumps(health).encode())):
            self.assertEqual(loop.recommended_timeout('http://unused','/building/evaluate-detail'),330)

    def test_evidence_metadata_and_rehashed_pixel_replacements_are_rejected(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp);current=root/'current.png';reference=root/'reference.png';profile_path=root/'profile.json'
            image=Image.new('RGB',(100,100));image.putdata([(x,y,(x+y)%256) for y in range(100) for x in range(100)]);image.save(current)
            Image.new('RGB',(100,100),(60,40,20)).save(reference)
            profile={'version':1,'regions':{x:{'current':[.1,.1,.9,.9],'reference':[.2,.2,.8,.8]} for x in loop.detail.REGIONS}}
            loop.save(profile_path,profile)
            record=loop.detail.evidence(current,reference,profile_path,root/'evidence',loop.digest)
            sources={'current':current,'reference':reference}
            alias=root/'same-pixels.png';alias.write_bytes(current.read_bytes())
            for mutation in ('source_alias','source_size','crop_box','role_swap','region_name','profile_hash','missing_row'):
                with self.subTest(mutation=mutation):
                    changed=copy.deepcopy(record);row=changed['images'][1]
                    if mutation=='source_alias':row['source']=str(alias)
                    if mutation=='source_size':row['source_size']=[120,100]
                    if mutation=='crop_box':row['crop_box']=[0,0,80,80]
                    if mutation=='role_swap':
                        for item in changed['images']:item['role']='reference' if item['role']=='current' else 'current'
                    if mutation=='region_name':row['region']='windows'
                    if mutation=='profile_hash':changed['profile_sha256']='0'*64
                    if mutation=='missing_row':changed['images'].pop()
                    with self.assertRaises(ValueError):loop.detail.verify_evidence(changed,profile_path,loop.digest,sources)
            changed=copy.deepcopy(record);row=changed['images'][1]
            Image.new('RGB',(80,80),(0,0,0)).save(row['path']);row['sha256']=loop.digest(row['path'])
            with self.assertRaisesRegex(ValueError,'pixels'):
                loop.detail.verify_evidence(changed,profile_path,loop.digest,sources)


class DetailModeRegressionTests(unittest.TestCase):
    def setUp(self):
        self.tmp=tempfile.TemporaryDirectory();self.addCleanup(self.tmp.cleanup)
        self.root=Path(self.tmp.name);self.run=self.root/'run'
        self.current=self.root/'current.png';self.reference=self.root/'reference.png'
        Image.new('RGB',(100,100),(20,40,60)).save(self.current)
        Image.new('RGB',(100,100),(60,40,20)).save(self.reference)
        self.profile=self.root/'profile.json'
        loop.save(self.profile,{'version':1,'regions':{x:{'current':[0,0,1,1],'reference':[0,0,1,1]} for x in loop.detail.REGIONS}})
        self.invoke('init','--input',str(self.current),'--reference',str(self.reference))

    def invoke(self,action,*extra):
        return loop.execute(loop.parser().parse_args([action,'--run',str(self.run),*extra]))

    def test_existing_v4_run_cannot_silently_ignore_detail_request(self):
        with patch.object(loop,'request',return_value={'ok':False}) as provider:
            with self.assertRaises(ValueError):
                self.invoke('check','--input',str(self.current),'--detail-profile',str(self.profile))
            provider.assert_not_called()

    def test_detail_inventory_cannot_accept_existing_v4_run(self):
        tools=str(Path(__file__).resolve().parents[1]/'tools/visual_review')
        with patch.object(sys,'path',[tools,*sys.path]):
            spec=importlib.util.spec_from_file_location('detail_batch_regression',Path(tools)/'building_batch.py')
            batch=importlib.util.module_from_spec(spec);spec.loader.exec_module(batch)
        row={'slot':45,'context':loop.CONTEXT,'run':str(self.run),'detail_profile':str(self.profile)}
        with self.assertRaises(ValueError):batch.inspect_run(row)

    def init_detail(self):
        self.run=self.root/'detail-run'
        self.invoke('init','--input',str(self.current),'--reference',str(self.reference),'--detail-profile',str(self.profile))

    def test_explicit_profile_content_must_match_but_formatting_may_differ(self):
        self.init_detail()
        same=self.root/'same-profile.json';same.write_text(json.dumps(json.loads(self.profile.read_text(encoding='utf-8'))),encoding='utf-8')
        self.assertEqual(self.invoke('status','--detail-profile',str(same))[0],0)
        changed=json.loads(same.read_text(encoding='utf-8'));changed['regions']['atrium']['current']=[.1,.1,.9,.9]
        loop.save(same,changed)
        with patch.object(loop,'request') as api:
            with self.assertRaises(ValueError):self.invoke('check','--input',str(self.current),'--detail-profile',str(same))
            api.assert_not_called()

    def test_detail_run_without_new_profile_keeps_saved_mode(self):
        self.init_detail()
        result=DetailTests().result()
        with patch.object(loop,'request',return_value=result) as api:
            self.assertEqual(self.invoke('check','--input',str(self.current))[0],0)
        self.assertEqual(api.call_args.args[1],'/building/evaluate-detail')
        self.assertEqual(len(api.call_args.args[2]),12)
        self.assertEqual(self.invoke('next')[0],0)

    def test_next_rejects_source_metadata_alias_even_when_pixels_match(self):
        self.init_detail()
        with patch.object(loop,'request',return_value=DetailTests().result()):
            self.assertEqual(self.invoke('check','--input',str(self.current))[0],0)
        state=json.loads((self.run/'state.json').read_text(encoding='utf-8'))
        source=Path(state['iterations'][-1]['current']);alias=self.root/'same-current.png';alias.write_bytes(source.read_bytes())
        state['iterations'][-1]['detail_evidence']['images'][0]['source']=str(alias)
        loop.save(self.run/'state.json',state)
        with self.assertRaises(ValueError):self.invoke('next')

    def test_crop_changed_during_api_cannot_pass(self):
        self.init_detail()
        def api(*unused):
            Image.new('RGB',(100,100),(0,0,0)).save(self.run/'detail-01/current-atrium.png')
            return DetailTests().result()
        with patch.object(loop,'request',side_effect=api):
            self.assertEqual(self.invoke('check','--input',str(self.current))[0],2)
        state=json.loads((self.run/'state.json').read_text(encoding='utf-8'))
        self.assertEqual(state['status'],'integrity_error');self.assertFalse(state['advance'])
        with self.assertRaises(ValueError):self.invoke('next')


if __name__=='__main__':unittest.main()
