#!/usr/bin/env python3
"""Update an idle Cubean VIEWE Full over HTTP without the WebSocket dashboard."""
import argparse,json,pathlib,sys,urllib.error,urllib.parse,urllib.request

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('address',help='Roaster address, e.g. http://192.168.8.108')
    p.add_argument('image',type=pathlib.Path,help='Cubean application _ota.bin file')
    args=p.parse_args();url=urllib.parse.urlsplit(args.address)
    if url.scheme!='http' or not url.hostname or url.username or url.password or url.path not in ('','/') or url.query or url.fragment:
        p.error('Use an HTTP roaster address with no path, e.g. http://192.168.8.108')
    if not args.image.name.endswith('_ota.bin') or not args.image.is_file():p.error('Select an existing _ota.bin application file, not _full.bin')
    data=args.image.read_bytes()
    if not 1024<=len(data)<=0x600000 or data[0]!=0xe9:p.error('File is not an application image within the OTA slot size')
    base=args.address.rstrip('/')
    # Direct local connection; do not send firmware through a configured proxy or follow redirects.
    class NoRedirect(urllib.request.HTTPRedirectHandler):
        def redirect_request(self,*args,**kwargs):return None
    opener=urllib.request.build_opener(urllib.request.ProxyHandler({}),NoRedirect())
    try:
        with opener.open(base+'/api/network',timeout=10) as r:status=json.load(r)
        if status.get('otaAllowed') is not True:
            sys.exit('Update blocked: finish the roast/cooling, select Standalone on the touchscreen, and turn all outputs off. Clear any fault after checking temperature.')
        print('Installed:',status.get('version','unknown'))
        print('Uploading',args.image.name,'— keep device power connected.')
        req=urllib.request.Request(base+'/api/update',data=data,headers={'Content-Type':'application/octet-stream'},method='POST')
        with opener.open(req,timeout=240) as r:result=json.load(r)
        if result.get('ok') is not True:sys.exit('Update was not confirmed: '+str(result))
        print('Image verified. Roaster is restarting. Reopen its address after startup and check the version.')
    except urllib.error.HTTPError as e:
        detail=e.read(2048).decode('utf-8','replace');sys.exit('Update request rejected: '+str(e.code)+' '+detail)
    except (OSError,ValueError) as e:
        sys.exit('Connection interrupted or invalid response: '+str(e)+'. Check the touchscreen and firmware version before retrying.')
if __name__=='__main__':main()
