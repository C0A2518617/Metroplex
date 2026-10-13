"""Acceptance history must never advance after failure or changed evidence."""
import contextlib
import base64
import importlib.util
import io
import json
from pathlib import Path
import sys
import tempfile
import subprocess
import unittest
from unittest.mock import patch
from urllib.error import HTTPError

spec=importlib.util.spec_from_file_location('building_loop',Path(__file__).resolve().parents[1]/'tools/visual_review/building_loop.py')
loop=importlib.util.module_from_spec(spec);spec.loader.exec_module(loop)
PNG=b'\x89PNG\r\n\x1a\nfixture'

def response(passed):
    return dict(loop.JUDGE,ok=True,gate={'passed':passed},evaluation={'verdict':'pass' if passed else 'revise','comparable':True,
                'criteria':[{'id':key,'status':'pass' if passed else 'revise'} for key in ('silhouette','facade','signage','storefront','rooftop')]})

class LoopTests(unittest.TestCase):
    def setUp(self):
        self.tmp=tempfile.TemporaryDirectory();self.addCleanup(self.tmp.cleanup)
        self.run=Path(self.tmp.name)/'run'
        self.input=Path(self.tmp.name)/'current.png';self.input.write_bytes(PNG)
        self.reference=Path(self.tmp.name)/'reference.png';self.reference.write_bytes(PNG+b'target')
        self.exe=Path(self.tmp.name)/'bin/metroplex.exe';self.exe.parent.mkdir();self.exe.write_bytes(b'fixture-exe')
        (self.exe.parent/'shaders').mkdir();(self.exe.parent/'shaders/basic.hlsl').write_text('shader',encoding='utf-8')
        self.invoke('init','--input',str(self.input),'--reference',str(self.reference))

    def invoke(self,*args):
        with patch.object(sys,'argv',['building_loop',*args,'--run',str(self.run),'--exe',str(self.exe)]),contextlib.redirect_stdout(io.StringIO()):return loop.main()

    def test_init_does_not_advance(self):
        with self.assertRaises(ValueError):self.invoke('next')

    def test_fail_and_error_do_not_advance(self):
        for response in [{'ok':False,'error':{'code':'timeout'}},{'ok':True,'gate':{'passed':False}}]:
            with patch.object(loop,'request',return_value=response):self.invoke('check','--input',str(self.input))
            with self.assertRaises(ValueError):self.invoke('next')

    def test_pass_then_changed_capture_stops(self):
        with patch.object(loop,'request',return_value=response(True)):
            self.assertEqual(self.invoke('check','--input',str(self.input)),0)
        self.assertEqual(self.invoke('next'),0)
        state=json.loads((self.run/'state.json').read_text(encoding='utf-8'))
        Path(state['iterations'][-1]['current']).write_bytes(PNG+b'changed')
        with self.assertRaises(ValueError):self.invoke('next')

    def test_changed_target_stops_before_api(self):
        (self.run/'target.png').write_bytes(PNG+b'changed')
        with patch.object(loop,'request') as api:
            with self.assertRaises(ValueError):self.invoke('check','--input',str(self.input))
            api.assert_not_called()

    def test_changed_review_cannot_advance(self):
        with patch.object(loop,'request',return_value=response(True)):self.invoke('check','--input',str(self.input))
        review=self.run/'review-01.json';review.write_text('{}',encoding='utf-8')
        with self.assertRaises(ValueError):self.invoke('next')

    def test_cap_stops_before_api(self):
        state=json.loads((self.run/'state.json').read_text(encoding='utf-8'));state['max_iterations']=1
        loop.save(self.run/'state.json',state)
        with patch.object(loop,'request',return_value={'ok':True,'gate':{'passed':False}}):self.invoke('check','--input',str(self.input))
        with patch.object(loop,'request') as api:
            with self.assertRaises(ValueError):self.invoke('check','--input',str(self.input))
            api.assert_not_called()

    def test_timeout_is_saved_and_cannot_advance(self):
        with patch.object(loop,'request',side_effect=ValueError('timeout')):
            self.assertEqual(self.invoke('check','--input',str(self.input)),3)
        state=json.loads((self.run/'state.json').read_text(encoding='utf-8'))
        self.assertEqual(state['status'],'api_error');self.assertEqual(len(state['iterations']),1)
        with self.assertRaises(ValueError):self.invoke('next')

    def test_cropped_capture_stops_before_billable_request(self):
        def fake_capture(command,**kwargs):
            out=Path(command[1].split('=',1)[1])
            (out/'asset_utility_capture.txt').write_text('specimen_index=45\nasset_count=1\nbuilding_frame_complete=0\nfile=current.png\n',encoding='utf-8')
            (out/'current.png').write_bytes(PNG)
        with patch.object(loop.subprocess,'run',side_effect=fake_capture),patch.object(loop,'request') as api:
            with self.assertRaises(ValueError):self.invoke('check')
            api.assert_not_called()

    def test_calibration_requires_both_controls_and_never_advances(self):
        for positive,negative,expected in [(True,False,0),(False,False,4),(True,True,4)]:
            responses=[response(positive),response(negative)]
            with patch.object(loop,'request',side_effect=responses):
                self.assertEqual(self.invoke('calibrate','--input',str(self.input),'--reference',str(self.reference)),expected)
        state=json.loads((self.run/'state.json').read_text(encoding='utf-8'))
        self.assertFalse(state['advance']);self.assertEqual(state['iterations'],[])

    def test_other_model_or_thinking_cannot_pass(self):
        for field,value in [('model','gemini-3.1-pro-preview'),('thinking_level','MEDIUM'),('judge_policy','old')]:
            result=response(True);result[field]=value
            with patch.object(loop,'request',return_value=result):
                self.assertEqual(self.invoke('check','--input',str(self.input)),4)
            with self.assertRaises(ValueError):self.invoke('next')

    def test_old_run_cannot_advance(self):
        state=json.loads((self.run/'state.json').read_text(encoding='utf-8'));state.pop('judge')
        loop.save(self.run/'state.json',state)
        with self.assertRaises(ValueError):self.invoke('next')

    def test_gate_cannot_override_gemini_revision(self):
        result=response(True);result['evaluation']['criteria'][0]['status']='revise'
        with patch.object(loop,'request',return_value=result):
            self.assertEqual(self.invoke('check','--input',str(self.input)),4)
        with self.assertRaises(ValueError):self.invoke('next')

    def fake_capture(self, command, **kwargs):
        out=Path(command[1].split('=',1)[1])
        (out/'asset_utility_capture.txt').write_text('specimen_index=45\nasset_count=1\nbuilding_frame_complete=1\nfile=current.png\n',encoding='utf-8')
        (out/'current.png').write_bytes(PNG)
        self.assertEqual(kwargs['cwd'],self.exe.parent.resolve())
        self.assertFalse(any(part.startswith('--quality-appearance=') for part in command))

    def test_runtime_change_during_api_cannot_pass(self):
        def provider(*args):
            (self.exe.parent/'shaders/basic.hlsl').write_text('changed',encoding='utf-8')
            return response(True)
        with patch.object(loop.subprocess,'run',side_effect=self.fake_capture),patch.object(loop,'request',side_effect=provider):
            self.assertEqual(self.invoke('check'),2)
        state=json.loads((self.run/'state.json').read_text(encoding='utf-8'))
        self.assertEqual(state['status'],'integrity_error');self.assertFalse(state['advance'])

    def test_snapshot_pass_survives_other_build_but_not_snapshot_change(self):
        with patch.object(loop.subprocess,'run',side_effect=self.fake_capture),patch.object(loop,'request',return_value=response(True)):
            self.assertEqual(self.invoke('check'),0)
        with patch.object(loop,'DEFAULT_EXE',Path(self.tmp.name)/'unrelated-new-build.exe'):
            self.assertEqual(self.invoke('next'),0)
        (self.exe.parent/'shaders/basic.hlsl').write_text('changed',encoding='utf-8')
        with self.assertRaises(ValueError):self.invoke('next')

    def test_capture_change_rejected_before_api(self):
        def changed_capture(command,**kwargs):
            self.fake_capture(command,**kwargs)
            self.exe.write_bytes(b'changed')
        with patch.object(loop.subprocess,'run',side_effect=changed_capture),patch.object(loop,'request') as call:
            with self.assertRaises(ValueError):self.invoke('check')
            call.assert_not_called()

    def test_run_lock_excludes_another_process(self):
        with loop.file_lock(self.run/'run.lock'):
            command=['python3','-X','utf8',str(Path(loop.__file__)),'init','--run',str(self.run),'--input',str(self.input),'--reference',str(self.reference)]
            result=subprocess.run(command,capture_output=True,text=True,encoding='utf-8',timeout=10)
            self.assertEqual(result.returncode,2)
            self.assertIn('別プロセス',result.stderr)
        self.assertFalse((self.run/'run.lock').exists())

    def test_original_source_changed_blocks_check(self):
        self.reference.write_bytes(PNG+b'changed-source')
        with patch.object(loop,'request') as call:
            with self.assertRaises(ValueError):self.invoke('check','--input',str(self.input))
            call.assert_not_called()

    def test_target_error_requires_explicit_resume(self):
        newrun=Path(self.tmp.name)/'failed-target'
        argv=['init','--run',str(newrun),'--input',str(self.input)]
        with patch.object(loop,'request',return_value={'ok':False,'error':{'code':'gemini_timeout'}}):
            with contextlib.redirect_stdout(io.StringIO()):self.assertEqual(loop.main(argv),3)
        before_hash=loop.digest(newrun/'before.png')
        with patch.object(loop,'request') as call:
            with self.assertRaises(ValueError):loop.main(argv)
            call.assert_not_called()
        raw=PNG+b'generated'
        target={'ok':True,'image':{'mime_type':'image/png','data':base64.b64encode(raw).decode(),'sha256':loop.hashlib.sha256(raw).hexdigest()}}
        with patch.object(loop,'request',return_value=target),contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(loop.main(['resume-target','--run',str(newrun)]),0)
        state=json.loads((newrun/'state.json').read_text(encoding='utf-8'))
        self.assertEqual(len(state['target_attempts']),2)
        self.assertEqual(loop.digest(newrun/'before.png'),before_hash)
        with self.assertRaises(ValueError):loop.main(['resume-target','--run',str(newrun)])

    def test_safe_admission_retry_and_no_paid_retry(self):
        def error(code,status=503):
            return HTTPError('http://localhost',status,'test',{},io.BytesIO(json.dumps({'ok':False,'error':{'code':code,'retryable':True}}).encode()))
        with patch.object(loop,'recommended_timeout',return_value=330),patch.object(loop.time,'sleep'),patch.object(loop,'urlopen',side_effect=[error('server_busy'),io.BytesIO(b'{"ok":true}')]) as call:
            result=loop.request('http://localhost','/building/evaluate',[],'')
        self.assertTrue(result['ok']);self.assertEqual(call.call_count,2)
        self.assertEqual(call.call_args.kwargs['timeout'],330)
        self.assertFalse(result['client_admission_attempts'][0]['gemini_sent'])
        with patch.object(loop,'recommended_timeout',return_value=330),patch.object(loop,'urlopen',side_effect=error('gemini_timeout',504)) as call:
            result=loop.request('http://localhost','/building/evaluate',[],'')
        self.assertFalse(result['ok']);self.assertEqual(call.call_count,1)

    def test_health_timeout_and_fallback(self):
        with patch.object(loop,'urlopen',return_value=io.BytesIO(b'{"judge_recommended_timeout_seconds":330}')):
            self.assertEqual(loop.recommended_timeout('http://localhost','/building/evaluate'),330)
        with patch.object(loop,'urlopen',side_effect=TimeoutError):
            self.assertEqual(loop.recommended_timeout('http://localhost','/building/evaluate'),450)

if __name__=='__main__':unittest.main()
