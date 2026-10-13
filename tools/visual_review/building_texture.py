#!/usr/bin/env python3
"""Generate a dedicated model texture through the shared queued Gemini service."""
import argparse
import base64
import json
from pathlib import Path
import building_loop as loop

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--reference',type=Path,required=True)
    parser.add_argument('--brief',type=Path,required=True)
    parser.add_argument('--output',type=Path,required=True)
    parser.add_argument('--server',default='http://127.0.0.1:8765')
    args=parser.parse_args()
    output=args.output.resolve()
    if output.exists():raise ValueError('Existing generated texture is fixed; choose a new versioned filename.')
    brief=args.brief.read_text(encoding='utf-8-sig')
    reference=args.reference.resolve()
    result=loop.request(args.server,'/asset/texture',[loop.encode(reference,'reference')],brief)
    blob=result.pop('image',None)
    output.parent.mkdir(parents=True,exist_ok=True)
    loop.save(output.with_suffix('.json'),dict(result,brief=brief,reference=str(reference),reference_sha256=loop.digest(reference)))
    if not result.get('ok') or not blob:raise ValueError('Texture generation failed; inspect saved response. No automatic retry.')
    raw=base64.b64decode(blob['data'],validate=True)
    extension={'image/png':'.png','image/jpeg':'.jpg','image/webp':'.webp'}[blob['mime_type']]
    output=output.with_suffix(extension)
    if output.exists():raise ValueError('Existing texture cannot be overwritten.')
    output.write_bytes(raw)
    if loop.digest(output)!=blob['sha256']:raise ValueError('Texture hash mismatch.')
    print(json.dumps({'output':str(output),'model':result['model'],'sha256':blob['sha256']},ensure_ascii=False))

if __name__=='__main__':main()
