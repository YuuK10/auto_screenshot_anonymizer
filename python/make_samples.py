"""Generate synthetic test screenshots containing fake sensitive data."""
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

HERE = Path(__file__).resolve().parent.parent / "samples"


def font(size, mono=False):
    names = ["consola.ttf", "cour.ttf"] if mono else ["segoeui.ttf", "arial.ttf"]
    for n in names:
        try:
            return ImageFont.truetype(n, size)
        except OSError:
            pass
    return ImageFont.load_default()


def render(name, lines, bg, fg, mono, size=18, width=1100):
    f = font(size, mono)
    h = 30 + len(lines) * (size + 10)
    img = Image.new("RGB", (width, h), bg)
    d = ImageDraw.Draw(img)
    y = 15
    for line in lines:
        d.text((20, y), line, fill=fg, font=f)
        y += size + 10
    img.save(HERE / name)


render("http_request.png", [
    "POST /api/v1/account/update HTTP/1.1",
    "Host: portal.example-bank.be",
    "Authorization: Bearer eyJhbGciOiJIUzI1NiJ9.eyJzdWIiOiJqZGVwcmV6In0.Qm9ndXNTaWduYXR1cmUxMjM",
    "Cookie: SESSIONID=8f3a2c91d7e44b0a9c1e; csrftoken=Zx81LmQ02pAbR7",
    "Content-Type: application/json",
    "",
    '{"firstName": "Julie", "lastName": "Deprez", "email": "julie.deprez@example.com",',
    ' "phone": "+32 475 12 34 56", "nationalNumber": "85.07.30-033.28"}',
    "",
    "HTTP/1.1 200 OK",
    "Set-Cookie: refresh_token=r7Yq2LmN0pXc44TzKb19; HttpOnly; Secure",
], "white", "black", True)

render("contact_card.png", [
    "Customer details",
    "Name:      Marc Vandenberghe",
    "Address:   Rue de la Loi 42, 1040 Etterbeek, Belgium",
    "Phone:     02 512 34 56",
    "Email:     m.vandenberghe@example.org",
    "Born:      14/03/1979",
    "IBAN:      BE71 0961 2345 6769",
    "Status:    Active customer since 2015",
], "#f3f3f3", "#222222", False, size=22, width=900)

render("terminal.png", [
    "jdoe@devbox-17:~/projects$ export GITHUB_TOKEN=ghp_9fK2mQx7LpA0zR4tYb8NcV1wE6sD3hJ5uI0o",
    "jdoe@devbox-17:~/projects$ ssh admin@10.42.8.15",
    "admin@10.42.8.15's password:",
    "Last login: Mon Nov  9 08:12:44 2026 from 192.168.1.23",
    "[admin@db-prod ~]$ psql -U app -h localhost",
    "psql (16.2) Type \"help\" for help.",
], "#0c0c0c", "#cccccc", True, size=18, width=1100)
print("ok")
