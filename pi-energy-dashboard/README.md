# Pi Energy Dashboard (Firebase + Flask)

This project runs on Raspberry Pi and shows your ESP32 meter data from Firebase Realtime Database.

## 1) Copy project to Raspberry Pi

Copy this whole folder to your Pi, then open terminal in this folder.

## 2) Install dependencies

```bash
sudo apt update
sudo apt install -y python3-venv python3-pip
python3 -m venv .venv
source .venv/bin/activate
pip install -r requirements.txt
```

## 3) Firebase credentials

1. Firebase Console -> Project settings -> Service accounts
2. Generate private key JSON
3. Save it in this folder as `serviceAccountKey.json`

## 4) Configure environment

```bash
cp .env.example .env
```

Edit `.env` if needed:
- `FIREBASE_DB_URL`
- `FIREBASE_DATA_PATH` (default `/Reading/meter`)
- `FIREBASE_CREDENTIALS`

## 5) Run app

```bash
source .venv/bin/activate
python app.py
```

Open in browser:

```text
http://<PI_IP>:5000
```

## API endpoints

- `GET /api/health`
- `GET /api/data`
- `GET /api/filter?type=24h|7d|30d`
- `POST /api/payment` form field: `amount`

## Optional: Auto-start with systemd

Copy `deploy/pi-energy-dashboard.service` to `/etc/systemd/system/` and adjust paths.

```bash
sudo systemctl daemon-reload
sudo systemctl enable pi-energy-dashboard
sudo systemctl start pi-energy-dashboard
sudo systemctl status pi-energy-dashboard
```
