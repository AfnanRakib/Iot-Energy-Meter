import os
import sys

from dotenv import load_dotenv
from flask import Flask, jsonify, render_template, request

import firebase_admin
from firebase_admin import credentials, db

# Add blockchain module to path
blockchain_path = os.path.join(os.path.dirname(__file__), 'blockchain')
if blockchain_path not in sys.path:
    sys.path.insert(0, blockchain_path)


# Load .env.local for local testing, fallback to .env for production
load_dotenv('.env.local')
load_dotenv()  # Fallback to .env if .env.local doesn't exist

FLASK_HOST = os.getenv("FLASK_HOST", "0.0.0.0")
FLASK_PORT = int(os.getenv("FLASK_PORT", "5000"))
FIREBASE_DB_URL = os.getenv(
    "FIREBASE_DB_URL",
    "https://bd-electricity-default-rtdb.asia-southeast1.firebasedatabase.app/",
)
FIREBASE_DATA_PATH = os.getenv("FIREBASE_DATA_PATH", "/Reading/meter1")
FIREBASE_CREDENTIALS = os.getenv("FIREBASE_CREDENTIALS", "serviceAccountKey.json")
RATE_PER_UNIT = float(os.getenv("RATE_PER_UNIT", "8.0"))

app = Flask(__name__)

# Blockchain manager instance (initialized on startup)
blockchain_manager = None


def init_blockchain() -> None:
    """Initialize blockchain connection if configured"""
    global blockchain_manager

    if not os.getenv("BILL_CONTRACT_ADDRESS"):
        print("⚠️  Blockchain not configured - bill generation will be disabled")
        return

    try:
        from blockchain_manager import BlockchainBillManager
        blockchain_manager = BlockchainBillManager()
        print("✓ Blockchain manager initialized")
    except ImportError:
        print("⚠️  Web3 not installed - blockchain features disabled")
    except Exception as e:
        print(f"⚠️  Blockchain initialization failed: {e}")
        print("   Blockchain features will be disabled")


def init_firebase() -> None:
    if firebase_admin._apps:
        return

    if not os.path.exists(FIREBASE_CREDENTIALS):
        raise FileNotFoundError(
            f"Firebase credentials not found: {FIREBASE_CREDENTIALS}. "
            "Download a service account key JSON and place it in project root."
        )

    cred = credentials.Certificate(FIREBASE_CREDENTIALS)
    firebase_admin.initialize_app(
        cred,
        {
            "databaseURL": FIREBASE_DB_URL,
        },
    )


def normalize_meter_selection(meter: str | None) -> str:
    selected = (meter or "combined").strip().lower()
    if selected in {"meter1", "meter2", "combined"}:
        return selected
    return "combined"


def read_meter_node(path: str) -> dict:
    meter_ref = db.reference(path)
    raw = meter_ref.get() or {}

    current_reading = float(raw.get("currentReading", 0.0) or 0.0)
    current_voltage = float(raw.get("currentVoltage", 0.0) or 0.0)
    power_watts = float(raw.get("powerWatts", 0.0) or 0.0)
    total_units = float(raw.get("totalUnits", 0.0) or 0.0)
    usage_24h = float(raw.get("current24hUsage", 0.0) or 0.0)
    usage_7d = float(raw.get("current7daysUsage", 0.0) or 0.0)
    usage_30d = float(raw.get("current30daysUsage", 0.0) or 0.0)
    last_update_time = int(raw.get("lastUpdateTime", 0) or 0)
    last_payment_amount = float(raw.get("lastPaymentAmount", 0.0) or 0.0)
    last_payment_units = float(raw.get("lastPaymentUnits", 0.0) or 0.0)
    last_payment_time = int(raw.get("lastPaymentTime", 0) or 0)

    total_bill = total_units * RATE_PER_UNIT
    pending_bill = total_bill - last_payment_amount

    return {
        "currentReading": current_reading,
        "currentVoltage": current_voltage,
        "powerWatts": power_watts,
        "totalUnits": total_units,
        "current24hUsage": usage_24h,
        "current7daysUsage": usage_7d,
        "current30daysUsage": usage_30d,
        "lastUpdateTime": last_update_time,
        "lastPaymentAmount": last_payment_amount,
        "lastPaymentUnits": last_payment_units,
        "lastPaymentTime": last_payment_time,
        "totalBillAmount": total_bill,
        "pendingAmount": pending_bill,
        "ratePerUnit": RATE_PER_UNIT,
    }


def combine_meter_data(meter1_data: dict, meter2_data: dict) -> dict:
    current_reading = meter1_data["currentReading"] + meter2_data["currentReading"]
    current_voltage = (meter1_data["currentVoltage"] + meter2_data["currentVoltage"]) / 2.0
    power_watts = meter1_data["powerWatts"] + meter2_data["powerWatts"]
    total_units = meter1_data["totalUnits"] + meter2_data["totalUnits"]
    usage_24h = meter1_data["current24hUsage"] + meter2_data["current24hUsage"]
    usage_7d = meter1_data["current7daysUsage"] + meter2_data["current7daysUsage"]
    usage_30d = meter1_data["current30daysUsage"] + meter2_data["current30daysUsage"]
    last_update_time = max(meter1_data["lastUpdateTime"], meter2_data["lastUpdateTime"])
    last_payment_amount = meter1_data["lastPaymentAmount"] + meter2_data["lastPaymentAmount"]
    last_payment_units = meter1_data["lastPaymentUnits"] + meter2_data["lastPaymentUnits"]
    last_payment_time = max(meter1_data["lastPaymentTime"], meter2_data["lastPaymentTime"])
    total_bill = total_units * RATE_PER_UNIT
    pending_bill = total_bill - last_payment_amount

    return {
        "currentReading": current_reading,
        "currentVoltage": current_voltage,
        "powerWatts": power_watts,
        "totalUnits": total_units,
        "current24hUsage": usage_24h,
        "current7daysUsage": usage_7d,
        "current30daysUsage": usage_30d,
        "lastUpdateTime": last_update_time,
        "lastPaymentAmount": last_payment_amount,
        "lastPaymentUnits": last_payment_units,
        "lastPaymentTime": last_payment_time,
        "totalBillAmount": total_bill,
        "pendingAmount": pending_bill,
        "ratePerUnit": RATE_PER_UNIT,
    }


def read_meter_data(meter: str | None = None) -> dict:
    selected_meter = normalize_meter_selection(meter)

    if selected_meter == "combined":
        meter1_data = read_meter_node("/Reading/meter1")
        meter2_data = read_meter_node("/Reading/meter2")
        combined_data = combine_meter_data(meter1_data, meter2_data)
        combined_data["meter"] = "combined"
        return combined_data

    meter_path = f"/Reading/{selected_meter}"
    data = read_meter_node(meter_path)
    data["meter"] = selected_meter
    return data


@app.get("/")
def home() -> str:
    return render_template("index.html")


@app.get("/api/health")
def health():
    return jsonify({"status": "ok"})


@app.get("/api/data")
def api_data():
    try:
        meter = request.args.get("meter", "combined")
        return jsonify(read_meter_data(meter))
    except Exception as exc:
        return jsonify({"error": str(exc)}), 500


@app.get("/api/filter")
def api_filter():
    try:
        period = request.args.get("type", "24h")
        meter = request.args.get("meter", "combined")
        selected_meter = normalize_meter_selection(meter)
        data = read_meter_data(selected_meter)

        usage_map = {
            "24h": data["current24hUsage"],
            "7d": data["current7daysUsage"],
            "30d": data["current30daysUsage"],
        }

        usage = float(usage_map.get(period, data["current24hUsage"]))
        return jsonify(
            {
                "type": period,
                "meter": selected_meter,
                "usage": usage,
                "cost": usage * RATE_PER_UNIT,
                "ratePerUnit": RATE_PER_UNIT,
            }
        )
    except Exception as exc:
        return jsonify({"error": str(exc)}), 500


@app.post("/api/blockchain/generate-bill")
def blockchain_generate_bill():
    """
    Generate a bill on Ethereum blockchain
    Expected POST data: { period: "24h" | "7d" | "30d" }
    """
    if not blockchain_manager:
        return jsonify({
            "error": "Blockchain not configured",
            "message": "Bill contract not deployed or blockchain disabled"
        }), 503

    try:
        period = request.json.get("period", "24h") if request.json else "24h"
        meter = request.json.get("meter", "combined") if request.json else "combined"
        selected_meter = normalize_meter_selection(meter)

        meter_data = read_meter_data(selected_meter)

        usage_map = {
            "24h": meter_data["current24hUsage"],
            "7d": meter_data["current7daysUsage"],
            "30d": meter_data["current30daysUsage"],
        }

        kwh_consumed = usage_map.get(period, meter_data["current24hUsage"])
        kwh_consumed = max(0.0, kwh_consumed)
        bill_amount = kwh_consumed * RATE_PER_UNIT

        if kwh_consumed < 0.001:
            return jsonify({
                "success": False,
                "error": "Insufficient usage",
                "message": f"Usage for {period} is {kwh_consumed:.4f} kWh. Cannot generate bill with zero or negative usage."
            }), 400

        bill_amount_int = max(1, int(bill_amount * 100))
        kwh_int = max(1, int(kwh_consumed * 1000))
        rate_int = int(RATE_PER_UNIT * 10)

        user_address = os.getenv("WALLET_ADDRESS")

        result = blockchain_manager.generate_bill(
            user_address=user_address,
            bill_amount=bill_amount_int,
            kwh_consumed=kwh_int,
            rate_per_unit=rate_int
        )

        if result.get("success"):
            return jsonify({
                "success": True,
                "message": result.get("message"),
                "tx_hash": result.get("tx_hash"),
                "explorer_url": result.get("explorer_url"),
                "bill_details": {
                    "meter": selected_meter,
                    "period": period,
                    "kwh_consumed": kwh_consumed,
                    "rate_per_unit": RATE_PER_UNIT,
                    "bill_amount": bill_amount,
                    "timestamp": result.get("block_number")
                }
            }), 201
        return jsonify({
            "success": False,
            "error": result.get("error"),
            "message": result.get("message")
        }), 400

    except Exception as e:
        import traceback
        traceback.print_exc()
        return jsonify({
            "success": False,
            "error": str(e),
            "message": "Failed to generate bill on blockchain"
        }), 500


@app.get("/api/blockchain/status")
def blockchain_status():
    """Check blockchain connectivity status"""
    if not blockchain_manager:
        return jsonify({
            "connected": False,
            "message": "Blockchain not configured or disabled"
        })

    try:
        is_connected = blockchain_manager.w3.is_connected()
        return jsonify({
            "connected": is_connected,
            "network": "Sepolia Testnet" if is_connected else "Disconnected",
            "contract_address": blockchain_manager.contract_address
        })
    except Exception as e:
        return jsonify({
            "connected": False,
            "error": str(e)
        })


if __name__ == "__main__":
    init_firebase()
    init_blockchain()
    app.run(host=FLASK_HOST, port=FLASK_PORT, debug=False)
