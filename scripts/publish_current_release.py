"""Run in Actions with its scoped token. Never overwrite immutable release assets."""
from pathlib import Path
import base64, hashlib, json, os, urllib.request, urllib.parse, urllib.error
ROOT = Path(__file__).resolve().parents[1]
version = json.loads((ROOT/'package.json').read_text(encoding='utf8'))['version']
tag = 'v'+version
repo = os.environ['GH_REPO']
files = [ROOT/'releases'/f'Bili-Space-{version}-win64.zip', ROOT/'releases'/f'Bili-Space-{version}-Setup.exe']
if tuple(map(int,version.split('.'))) >= (0,1,50):
    files += [ROOT/'releases'/f'Bili-Space-{version}-{name}' for name in ['win7-x64.zip','macos-universal.zip','linux.deb']]
    assert all(p.is_file() for p in files), 'All platform packages are required before publication'
# 没签名的 iOS 包：打出来了就一起发，没打出来不挡其它平台
ios = ROOT/'releases'/f'Bili-Space-{version}-ios-unsigned.ipa'
# 安卓和 iOS 包暂时不随版本更新（0.1.82 起），用户继续用之前发布的版本
# if ios.is_file(): files.append(ios)
manifest = None
if tuple(map(int,version.split('.'))) >= (0,1,38):
    zipfile, setup = files[:2]
    # A release titled 小更新 installs quietly: downloaded in the background and applied when the user next quits.
    silent = '小更新' in (ROOT/'docs'/'releases'/f'RELEASE-{version}.md').read_text(encoding='utf8').splitlines()[0]
    manifest = {'schema':1,'appId':'bili-space','platform':'windows-x64','version':version,'minimumSupportedVersion':'0.1.0','force':False,'silent':silent,
        'downloadUrl':f'https://bili.gvqi.top/releases/{zipfile.name}','sha256':hashlib.sha256(zipfile.read_bytes()).hexdigest(),'size':zipfile.stat().st_size,
        'setupUrl':f'https://github.com/{repo}/releases/download/{tag}/{setup.name}','setupSha256':hashlib.sha256(setup.read_bytes()).hexdigest(),'setupSize':setup.stat().st_size,
        'changelog':[line[2:].strip() for line in (ROOT/'docs'/'releases'/f'RELEASE-{version}.md').read_text(encoding='utf8').splitlines() if line.startswith('- ')]}
    manifest_file=ROOT/'releases/windows-x64.json'
    manifest_file.write_text(json.dumps(manifest,ensure_ascii=False,indent=2),encoding='utf8',newline='\n')
    files.append(manifest_file)
checksums = {p.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in files}
sums = ROOT/'releases/SHA256SUMS.txt'
sums.write_text(''.join(f'{digest}  {name}\n' for name,digest in checksums.items()), encoding='utf8', newline='\n')
checksums[sums.name] = hashlib.sha256(sums.read_bytes()).hexdigest(); files.append(sums)
def api(path,method='GET',data=None,content_type='application/json'):
    url = path if path.startswith('https://') else f'https://api.github.com/repos/{repo}'+path
    assert url.startswith(f'https://api.github.com/repos/{repo}/') or url.startswith(f'https://uploads.github.com/repos/{repo}/')
    body = json.dumps(data).encode() if data is not None and content_type=='application/json' else data
    request = urllib.request.Request(url,data=body,method=method,headers={'Authorization':'Bearer '+os.environ['GH_TOKEN'], 'User-Agent':'Bili-Space-release','Content-Type':content_type})
    with urllib.request.urlopen(request, timeout=60) as r: body=r.read(); return json.loads(body) if body else None
release = next((r for r in api('/releases?per_page=100') if r['tag_name']==tag),None)
release_name=json.loads((ROOT/'assets/app-info.json').read_text(encoding='utf8')).get('releaseName','Bili-Space '+version)
metadata={'tag_name':tag,'target_commitish':os.environ['GITHUB_SHA'],'name':release_name,'body':(ROOT/'docs'/'releases'/f'RELEASE-{version}.md').read_text(encoding='utf8')}
if release is None: release = api('/releases','POST',{**metadata,'draft':True})
elif release['draft']: release = api('/releases/'+str(release['id']),'PATCH',metadata)
for p in files:
    existing = next((a for a in release['assets'] if a['name']==p.name), None)
    # 撤回的版本（删了标签）会变回草稿，草稿里的旧安装包可以换；已经公开的绝不覆盖
    if existing and release['draft'] and existing.get('digest') != 'sha256:'+checksums[p.name]:
        api('/releases/assets/'+str(existing['id']),'DELETE'); existing = None
    if existing:
        assert existing.get('digest') == 'sha256:'+checksums[p.name], 'Existing asset mismatch; refusing overwrite'
    else:
        api(release['upload_url'].split('{')[0]+'?name='+urllib.parse.quote(p.name),'POST',p.read_bytes(),'application/octet-stream')
release = api('/releases/'+str(release['id']))
for name,digest in checksums.items():
    asset = next(a for a in release['assets'] if a['name']==name)
    assert asset['digest']=='sha256:'+digest
api('/releases/'+str(release['id']),'PATCH',{'draft':False,'make_latest':'true'})
if manifest is not None:
    path='/contents/update-site/public/updates/windows-x64.json'
    try: previous=api(path+'?ref=master')
    except urllib.error.HTTPError as error:
        if error.code!=404: raise
        previous=None
    content=json.dumps(manifest,ensure_ascii=False,indent=2).encode()
    if previous is None or base64.b64decode(previous['content'])!=content:
        change={'message':f'Publish verified {version} in-app update manifest','branch':'master','content':base64.b64encode(content).decode()}
        if previous: change['sha']=previous['sha']
        api(path,'PUT',change)
print(json.dumps({'tag':tag,'checksums':checksums,'published':True}))
