# Blockchain Setup - Quick Reference

## 5-Minute Checklist

blockchain wallet:
Address:     0x94B6cA511EFF1A1676aaeeE964866dA7fF0B10eC
Private Key: 9b7181760911da7270eaf189acc3f3384b9493a23ec27912914c6d8f72d9b6cb

- [ ] Infura API key (get from infura.io)
- [ ] Ethereum wallet address (0x...)
- [ ] Wallet private key (0x...)
- [ ] Deployed contract address (from Remix)
- [ ] Sepolia test ETH (from faucet)

## Commands to Run on Pi

```bash
# SSH into Pi
ssh pi@raspberrypi

# Navigate to project
cd /home/pi/pi-energy-dashboard

# Edit .env with blockchain config
nano .env

# Add these lines to .env:
# SEPOLIA_RPC_URL=https://sepolia.infura.io/v3/YOUR_KEY
# WALLET_ADDRESS=0x...
# WALLET_PRIVATE_KEY=0x...
# BILL_CONTRACT_ADDRESS=0x...

# Activate venv
. .venv/bin/activate

# Install web3 (if not already installed)
pip install web3==6.11.3

# Test blockchain connection
python3 << 'EOF'
from web3 import Web3
import os
from dotenv import load_dotenv
load_dotenv()
w3 = Web3(Web3.HTTPProvider(os.getenv("SEPOLIA_RPC_URL")))
print("✓ Connected" if w3.is_connected() else "✗ Failed")
EOF

# Restart Flask
fuser -k 5000/tcp || true
python app.py
```

## Contract Deployment (Remix.ethereum.org)

1. Go to Remix IDE
2. Create file: BillManager.sol
3. Paste [this code](../blockchain/BillManager.sol)
4. Compile (left sidebar)
5. Deploy with MetaMask
6. **Copy deployed address**

## Dashboard Usage

1. Open http://raspberrypi:5000
2. Select time period (24h/7d/30d)
3. Click "Generate Bill"
4. Wait for confirmation
5. Click transaction link to verify on Etherscan

## Troubleshooting

| Issue | Fix |
|-------|-----|
| "blockchain not configured" | Add BILL_CONTRACT_ADDRESS to .env |
| "Failed to connect" | Check SEPOLIA_RPC_URL and Infura key |
| "Not enough gas" | Get test ETH from Sepolia faucet |
| "Low on balance" | Transaction cost ~0.0002 ETH |
| "Slow transaction" | Wait 5 minutes, check Etherscan |

## Important Files

- [BLOCKCHAIN_SETUP.md](./BLOCKCHAIN_SETUP.md) - Full detailed guide
- [blockchain/BillManager.sol](./blockchain/BillManager.sol) - Smart contract
- [blockchain/blockchain_manager.py](./blockchain/blockchain_manager.py) - Python client

## Resources

- Sepolia Faucet: https://sepoliafaucet.com/
- Etherscan: https://sepolia.etherscan.io/
- Infura: https://infura.io/
- Remix IDE: https://remix.ethereum.org/
