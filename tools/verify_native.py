"""Verify source-derived geometry and framebuffer values, without reference images."""
from pathlib import Path
import subprocess,json,struct,hashlib,sys
root=Path(__file__).resolve().parents[1]
exe=root/'build'/('Debug' if '--debug' in sys.argv else 'Release')/'inject.exe'
out=root/'verification';out.mkdir(exist_ok=True)
states=['login','credentials','browser','no-game','select-game','loading','cache','finished','error','load-error','outdated']
expected={
 'login':{'bk/login_default':([278,197],[268,299]),'bk/login_default_btn':([252,242],[320,254])},
 'credentials':{'bk/login_creds':([278,183],[268,313]),'bk/login_creds_btn':([252,302],[320,194])},
 'browser':{'bk/login':([278,66],[268,352]),'bk/login/login2':([320,66],[190,352])},
 'select-game':{'bk/findmc3':([322,202],[320,294])},
}
def pixel(path,x,y):
 b=path.read_bytes();offset=struct.unpack_from('<I',b,10)[0];w,h=struct.unpack_from('<ii',b,18)
 assert (w,h)==(824,484)
 return list(b[offset+((h-1-y)*w+x)*4:offset+((h-1-y)*w+x)*4+4])

def compare_msaa_frames(left,right):
 a=left.read_bytes();b=right.read_bytes()
 assert len(a)==len(b)
 offset=struct.unpack_from('<I',a,10)[0]
 assert a[:offset]==b[:offset]
 differences=[abs(x-y) for x,y in zip(a[offset:],b[offset:])]
 # The driver's MSAA resolve may round an edge channel by one 8-bit step
 # between contexts. Keep a tight numerical bound, not a visual match claim.
 maximum=max(differences,default=0)
 changed=sum(d!=0 for d in differences)
 assert maximum<=1 and changed<=96,(left.name,right.name,maximum,changed)
 return {'maximum_channel_difference':maximum,'changed_channels':changed}

def check_text_layout(data,allow_scroll=False):
 assert data['text_audit'],('No glyph audit recorded',data['state'])
 bad=[t for t in data['text_audit'] if not t['input'] and
      (t['clipped_x'] or (t['clipped_y'] and not (allow_scroll and t['scrollable_y'])))]
 assert not bad,(data['state'],bad)
 visible=[t for t in data['text_audit'] if not t['input'] and not t['clipped']]
 for n,a in enumerate(visible):
  for b in visible[n+1:]:
   if a['window']!=b['window']:continue
   aa=a['bounds'];bb=b['bounds']
   assert min(aa[2],bb[2])-max(aa[0],bb[0])<.1 or min(aa[3],bb[3])-max(aa[1],bb[1])<.1,('Overlapping labels',a,b)
results=[]
for state in states:
 stem=out/state
 args=[str(exe),'--hidden','--state',state,'--demo-games','--settled','--fixed-dt','.01','--frames','8','--elapsed','6','--capture',str(stem.with_suffix('.bmp')),'--metrics',str(stem.with_suffix('.json'))]
 p=subprocess.run(args,capture_output=True,text=True,timeout=20)
 assert p.returncode==0,(state,p.returncode,p.stderr)
 data=json.loads(stem.with_suffix('.json').read_text())
 assert data['vertices']>0 and data['font_count']==13 and data['sizeof_style']==824
 assert data['msaa_samples']>=4 and data['anti_aliased_lines'] and data['anti_aliased_fill'],data
 assert data['desktop_alpha_enabled'] and not data['click_through_window'] and not data['custom_window_region'],data
 assert data['alpha_blend_factors']==[1,771],data
 check_text_layout(data)
 windows={w['name']:w for w in data['windows']}
 assert windows['bk']['pos']==[12,12] and windows['bk']['size']==[824,484]
 for name,(pos,size) in expected.get(state,{}).items():
  assert windows[name]['pos']==pos,(state,name,windows[name])
  assert windows[name]['size']==size,(state,name,windows[name])
 assert pixel(stem.with_suffix('.bmp'),600,100)==[26,25,26,255]
 assert pixel(stem.with_suffix('.bmp'),0,0)==[0,0,0,0]
 assert pixel(stem.with_suffix('.bmp'),2,240)==[0,0,0,0]
 # All pixels safely inside the rounded panel must remain opaque, including
 # PNGs, glyphs and antialiasing. The outer margin must remain transparent.
 bmp=stem.with_suffix('.bmp').read_bytes();offset=struct.unpack_from('<I',bmp,10)[0]
 for y in range(24,460):
  start=offset+((484-1-y)*824+24)*4
  assert min(bmp[start+3:start+(800-24)*4:4])==255,(state,'panel alpha hole',y)
 assert any(0<a<255 for a in bmp[offset+3::4]),(state,'missing soft edge/shadow')
 if state=='browser':assert pixel(stem.with_suffix('.bmp'),500,300)==[250,237,227,255]
 # Regression guard for the fork's line-centered helper, using actual glyph
 # vertices, not the requested child position. Stock TextUnformatted puts
 # this title at x=278 and must fail this check.
 if state=='login':
  bounds=windows['bk/login_default']['vertex_bounds']
  assert abs(bounds[0]-354)<.001 and abs(bounds[2]-470.797)<.002,bounds
  assert bounds[1]==199 and abs(bounds[3]-212.333)<.002,bounds
 results.append({'state':state,'status':'passed','vertices':data['vertices'],'frame_sha256':hashlib.sha256(stem.with_suffix('.bmp').read_bytes()).hexdigest()})
 print(state,'passed',flush=True)
# Repeat one fixed input to check deterministic output rather than trusting a nonempty frame.
p=subprocess.run([str(exe),'--hidden','--state','login','--settled','--fixed-dt','.01','--frames','8','--capture',str(out/'login-repeat.bmp')],capture_output=True,timeout=20)
assert p.returncode==0
login_repeatability=compare_msaa_frames(out/'login.bmp',out/'login-repeat.bmp')
# Drive the native ImGui event processing: choose credentials, attempt a
# disabled Login, focus/type both fields, submit, and verify password clearing.
p=subprocess.run([str(exe),'--hidden','--scenario','credentials-roundtrip','--settled','--fixed-dt','.01','--frames','20','--metrics',str(out/'interaction.json')],capture_output=True,timeout=20)
assert p.returncode==0,(p.returncode,p.stderr)
interaction=json.loads((out/'interaction.json').read_text())
assert interaction['scenario_trace']==['login']*3+['credentials']*12+['no-game']*5,interaction
assert interaction['username_length']==7 and interaction['password_length']==0,interaction
print('Native credential interaction passed',flush=True)
variants={
 'browser-failure':['--state','browser','--browser-failed'],
 'browser-message':['--state','browser','--browser-message','Browser authentication could not be completed. Please try again.'],
 'credential-error':['--state','credentials','--credential-error','Invalid credentials'],
 'wrapped-error':['--state','error','--error','A long error message that must wrap inside the recovered 336 pixel text area. Contact support for assistance.'],
 'game-crash':['--state','load-error','--game-crashed'],
 'browser-timeout':['--state','browser','--elapsed','13'],
 'load-timeout':['--state','loading','--elapsed','13'],
}
for name,options in variants.items():
 p=subprocess.run([str(exe),'--hidden','--settled','--fixed-dt','.01','--frames','8','--metrics',str(out/(name+'.json'))]+options,capture_output=True,timeout=20)
 assert p.returncode==0,(name,p.returncode,p.stderr)
 data=json.loads((out/(name+'.json')).read_text())
 assert data['vertices']>0
 check_text_layout(data)
 print(name,'passed',flush=True)
# Test an unsettled animation frame twice. The clock override must precede
# NewFrame; changing IO.DeltaTime after it does not make this deterministic.
for n in [1,2]:
 p=subprocess.run([str(exe),'--hidden','--state','login','--fixed-dt','.01','--frames','20','--capture',str(out/f'animation-{n}.bmp')],capture_output=True,timeout=20)
 assert p.returncode==0
animation_repeatability=compare_msaa_frames(out/'animation-1.bmp',out/'animation-2.bmp')
assert (out/'animation-1.bmp').read_bytes()!=(out/'login.bmp').read_bytes()
# Actual hover and click events over the original icon/capsule bounds.
for kind in ['hover','click']:
 for index,button in enumerate(['minimize','close']):
  name=f'{kind}-{button}'
  p=subprocess.run([str(exe),'--hidden','--settled','--state','login','--fixed-dt','.01','--frames','4','--scenario',name,'--capture',str(out/(name+'.bmp')),'--metrics',str(out/(name+'.json'))],capture_output=True,timeout=20)
  assert p.returncode==0,(name,p.returncode,p.stderr)
  data=json.loads((out/(name+'.json')).read_text())
  assert data['chrome_hover']==([True,False] if index==0 else [False,True]),(name,data)
  if kind=='click':assert data[button+'_requested'],(name,data)
  # Hover capsule is brighter; neighboring control remains idle.
  x=750 if index==0 else 782
  assert pixel(out/(name+'.bmp'),x,29)[0]>pixel(out/'login.bmp',x,29)[0],name
  print(name,'passed',flush=True)
# Verified original ends=5/10: square inner ends around a 2px separator.
# Each inner face stays flat from top to bottom, unlike an independent pill.
for y in range(25,48):
 for x in [765,766]:assert pixel(out/'login.bmp',x,y)==[26,25,26,255],(x,y)
 for x in [764,767]:assert pixel(out/'login.bmp',x,y)[0]>=28,(x,y)
for side in ['left','right']:
 name='click-seam-'+side
 p=subprocess.run([str(exe),'--hidden','--settled','--state','login','--fixed-dt','.01','--frames','4','--scenario',name,'--metrics',str(out/(name+'.json'))],capture_output=True,timeout=20)
 assert p.returncode==0,(name,p.returncode,p.stderr)
 data=json.loads((out/(name+'.json')).read_text())
 assert not data['close_requested'] and not data['minimize_requested'],data
 print(name,'passed',flush=True)
for state in ['credentials','browser','select-game','cache','error']:
 name='layout-stress-'+state
 options=['--state',state]
 if state=='select-game':options+=['--scenario','hover-game-title']
 p=subprocess.run([str(exe),'--hidden','--settled','--layout-stress','--fixed-dt','.01','--frames','8','--metrics',str(out/(name+'.json'))]+options,capture_output=True,timeout=20)
 assert p.returncode==0,(name,p.returncode,p.stderr)
 data=json.loads((out/(name+'.json')).read_text())
 check_text_layout(data,allow_scroll=True)
 if state=='select-game':
  assert any(t['text'].endswith('...') for t in data['text_audit']),data
  assert any('Tooltip' in t['window'] for t in data['text_audit']),data
 else:
  assert any(t['scrollable_y'] for t in data['text_audit']),data
  required={'credentials':['Back'],'browser':['Re-open','Cancel'],'cache':['Yes','No'],'error':['Contact']}[state]
  labels=[t['text'] for t in data['text_audit']]
  assert all(action in labels for action in required),(state,labels)
 print(name,'passed',flush=True)
p=subprocess.run([str(exe),'--hidden','--settled','--fixed-dt','.1','--frames','170','--scenario','injection-roundtrip','--metrics',str(out/'injection-roundtrip.json')],capture_output=True,timeout=30)
assert p.returncode==0,(p.returncode,p.stderr)
injection=json.loads((out/'injection-roundtrip.json').read_text())
trace=injection['scenario_trace'];changes=[s for n,s in enumerate(trace) if n==0 or trace[n-1]!=s]
assert changes==['select-game','loading','cache','finished'],changes
assert trace[:8]==['select-game']*8,trace[:10]
assert injection['stage']==30 and injection['test_injection'] and injection['progress']==1,injection
print('Native injection preview flow passed',flush=True)
completion=[]
for frame in [4,20,52,90]:
 destination=out/f'completion-{frame}.json'
 p=subprocess.run([str(exe),'--hidden','--state','loading','--settled','--fixed-dt','.01',
   '--complete-at-frame','1','--frames',str(frame),'--metrics',str(destination)],capture_output=True,timeout=20)
 assert p.returncode==0,(frame,p.returncode,p.stderr)
 completion.append(json.loads(destination.read_text()))
assert completion[0]['completion_active'] and completion[0]['completion_bar_width']==240
assert 0<completion[1]['completion_bar_width']<240 and completion[1]['progress']==1
assert completion[2]['completion_active'] and 0<completion[2]['completion_bar_width']<1
assert completion[3]['state']=='finished' and not completion[3]['completion_active']
assert completion[3]['close_requested'] and completion[3]['completion_bar_width']==0
assert all(data['completion_panel_alpha']==0 for data in completion)
assert not any('finished loading' in item['text'] or 'RIGHT SHIFT' in item['text'] or 'Close Window' in item['text']
               for data in completion for item in data['text_audit'])
print('Completion fills, collapses and exits without a message passed',flush=True)
composition_report=out/('composition-debug.json' if '--debug' in sys.argv else 'composition.json')
p=subprocess.run([str(exe),'--verify-composition',str(composition_report)],capture_output=True,timeout=20)
assert p.returncode==0,(p.returncode,p.stderr)
composition=json.loads(composition_report.read_text())
assert composition['outer_matches_both_desktop_backdrops'] and composition['content_unchanged_over_both_backdrops'],composition
print('Actual desktop transparency over two backdrops passed',flush=True)
report={'build_configuration':'Debug' if '--debug' in sys.argv else 'Release','states':results,'variants':list(variants),'credential_interaction':'passed','injection_preview':'passed','completion_animation':'fill, collapse and exit without a completion message passed','window_controls':'one pill, outer rounded ends, flat 2px separator; hover and clicks passed','text_layout':'glyph bounds and overlap checks passed','long_messages':'5 scrolling/ellipsis/tooltip cases passed','framebuffer_alpha':'transparent outer margin; every interior panel pixel alpha 255; soft edge/shadow present','desktop_composition':composition,'msaa_samples':4,'centered_glyph_vertices':'passed','login_repeatability':login_repeatability,'animation_repeatability':animation_repeatability,'screenshot_layout_measurements_used':False,'user_capture_reviewed':True,'pixel_equivalence_to_target':'not established; original layout with user-requested rendering fixes','io_layout':{'target':5408,'supplied_imgui':5400},'style_layout':{'target':824,'supplied_imgui':824}}
(out/('results-debug.json' if '--debug' in sys.argv else 'results.json')).write_text(json.dumps(report,indent=2),encoding='utf-8')
print('11 states, 7 variants, 5 long-message cases, text bounds, 2px separator, desktop transparency and injection preview passed.')
