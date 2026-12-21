#!/usr/bin/env python3
# Nova'nın kaydını panelden (/log) çeker; yalnızca okur, karta komut göndermez.
#   python3 kayit_cek.py [çıktı.txt]            karttaki son 64 KB'ı alır (kart daha eskisini tutmaz)
#   python3 kayit_cek.py --izle [çıktı.txt]     Ctrl+C'ye kadar izler, dosyaya ekler (uzun konuşmalar için)
# Şifre: ~/.nova_panel (curl ayar biçimi, tek satır: user = "nova:ŞİFRE"; chmod 600). Depoya girmez.
# Adres: NOVA_ADRES ya da nova.local. WSL nova.local'ı çözemezse IP, Windows'un curl'ünden öğrenilir.
import base64, os, re, socket, subprocess, sys, time, urllib.error, urllib.request


def adres():
    if os.environ.get('NOVA_ADRES'):
        return os.environ['NOVA_ADRES']
    try:
        return socket.gethostbyname('nova.local')
    except OSError:
        pass
    try:
        r = subprocess.run(['/mnt/c/Windows/System32/curl.exe', '-s', '-m', '8', '-o', 'NUL', '-w', '%{remote_ip}',
                            'http://nova.local/'], capture_output=True, text=True, timeout=15)
        ip = r.stdout.strip()
    except (OSError, subprocess.TimeoutExpired):
        ip = ''
    if not ip:
        sys.exit('HATA: nova.local bulunamadı (kart kapalı ya da başka ağda)')
    return ip


def yetki():
    with open(os.path.expanduser('~/.nova_panel'), encoding='utf-8') as f:
        m = re.search(r'user\s*=\s*"([^"]+)"', f.read())
    if not m:
        sys.exit('HATA: ~/.nova_panel içinde user = "nova:ŞİFRE" satırı yok')
    return 'Basic ' + base64.b64encode(m.group(1).encode()).decode()


def al(ip, kim, konum):
    q = urllib.request.Request(f'http://{ip}/log?from={konum}', headers={'Authorization': kim})
    with urllib.request.urlopen(q, timeout=8) as r:
        return r.read(), int(r.headers['X-Next']), bool(r.headers.get('X-Skip')), r.headers.get('X-Info', '')


def main():
    arg = sys.argv[1:]
    izle = '--izle' in arg
    arg = [a for a in arg if a != '--izle']
    cikti = arg[0] if arg else time.strftime('nova_kayit_%Y%m%d_%H%M.txt')
    ip, kim, konum, ilk, bilgi = adres(), yetki(), 0, True, ''
    with open(cikti, 'wb') as f:
        try:
            while True:
                try:
                    veri, sonraki, atlandi, bilgi = al(ip, kim, konum)
                except urllib.error.HTTPError as e:
                    sys.exit(f'HATA: panel HTTP {e.code}' + (' (şifre yanlış)' if e.code == 401 else ''))
                except OSError as e:
                    if not izle:
                        sys.exit(f'HATA: {ip} cevap vermedi: {e}')
                    time.sleep(5)
                    continue
                if sonraki < konum:
                    f.write('\n--- kart yeniden başladı ---\n'.encode())
                elif atlandi and not ilk:
                    f.write('\n[… kaydın bir kısmı atlandı …]\n'.encode())
                f.write(veri)
                f.flush()
                konum, ilk = sonraki, False
                if len(veri) >= 16 * 1024:      # kart bir istekte en çok 16 KB verir: devamı var
                    continue
                if not izle:
                    break
                time.sleep(5)
        except KeyboardInterrupt:
            pass
    b = (bilgi.split('|') + ['', '', ''])[:3]
    print(f'{cikti}: {os.path.getsize(cikti)} bayt | sürüm {b[0]}, {b[1]} dk açık, iç RAM {b[2]} KB')


main()
