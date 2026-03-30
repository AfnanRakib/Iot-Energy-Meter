"""
Blockchain integration for bill generation using Ethereum (Sepolia Testnet)
"""

from web3 import Web3
import json
import os
from dotenv import load_dotenv

load_dotenv()

class BlockchainBillManager:
    def __init__(self):
        """Initialize Web3 connection and load smart contract"""
        
        # Sepolia Testnet RPC endpoint
        self.rpc_url = os.getenv("SEPOLIA_RPC_URL", "https://sepolia.infura.io/v3/YOUR_INFURA_KEY")
        
        # Initialize Web3
        self.w3 = Web3(Web3.HTTPProvider(self.rpc_url))
        
        if not self.w3.is_connected():
            raise ConnectionError(f"Failed to connect to Ethereum network at {self.rpc_url}")
        
        # Wallet details
        self.wallet_address = os.getenv("WALLET_ADDRESS")
        self.private_key = os.getenv("WALLET_PRIVATE_KEY")
        
        if not self.wallet_address or not self.private_key:
            raise ValueError("Missing WALLET_ADDRESS or WALLET_PRIVATE_KEY in .env")
        
        # Convert to checksum address
        self.wallet_address = Web3.to_checksum_address(self.wallet_address)
        
        # Contract details
        self.contract_address = os.getenv("BILL_CONTRACT_ADDRESS")
        if not self.contract_address:
            raise ValueError("Missing BILL_CONTRACT_ADDRESS in .env")
        
        self.contract_address = Web3.to_checksum_address(self.contract_address)
        
        # Load contract ABI
        abi_path = os.path.join(os.path.dirname(__file__), "BillManager_ABI.json")
        if not os.path.exists(abi_path):
            raise FileNotFoundError(f"Contract ABI not found at {abi_path}")
        
        with open(abi_path, 'r') as f:
            contract_abi = json.load(f)
        
        # Create contract instance
        self.contract = self.w3.eth.contract(
            address=self.contract_address,
            abi=contract_abi
        )
    
    def get_account_nonce(self):
        """Get current nonce for wallet"""
        return self.w3.eth.get_transaction_count(self.wallet_address)
    
    def estimate_gas(self, function_call):
        """Estimate gas for a transaction"""
        try:
            gas_estimate = function_call.estimate_gas({
                'from': self.wallet_address
            })
            # Add 20% buffer
            return int(gas_estimate * 1.2)
        except Exception as e:
            print(f"Gas estimation error: {e}")
            return 100000  # Default fallback
    
    def generate_bill(self, user_address, bill_amount, kwh_consumed, rate_per_unit):
        """
        Generate a bill on blockchain
        
        Args:
            user_address (str): Ethereum address of user
            bill_amount (int): Bill amount in INR (multiply by 100 if decimal, e.g., 1000.50 -> 100050)
            kwh_consumed (int): kWh consumed (multiply by 1000 if decimal, e.g., 12.34 -> 12340)
            rate_per_unit (int): Rate per unit in INR (multiply by 10 if decimal, e.g., 8.5 -> 85)
        
        Returns:
            dict: Transaction details including hash and bill ID
        """
        
        try:
            # Validate user address
            user_address = Web3.to_checksum_address(user_address)
            
            # Call contract function
            function_call = self.contract.functions.generateBill(
                user_address,
                int(bill_amount),
                int(kwh_consumed),
                int(rate_per_unit)
            )
            
            # Estimate gas
            gas = self.estimate_gas(function_call)
            
            # Get current gas price
            gas_price = self.w3.eth.gas_price
            
            # Get nonce
            nonce = self.get_account_nonce()
            
            # Build transaction
            tx = function_call.build_transaction({
                'from': self.wallet_address,
                'gas': gas,
                'gasPrice': gas_price,
                'nonce': nonce,
                'chainId': 11155111  # Sepolia chain ID
            })
            
            # Sign transaction
            signed_tx = self.w3.eth.account.sign_transaction(
                tx,
                private_key=self.private_key
            )
            
            # Send transaction (Web3.py 7.x uses raw_transaction instead of rawTransaction)
            tx_hash = self.w3.eth.send_raw_transaction(signed_tx.raw_transaction)
            tx_hash_hex = tx_hash.hex()
            
            # Wait for receipt (with timeout)
            print(f"Bill transaction sent: {tx_hash_hex}")
            print("Waiting for confirmation...")
            
            receipt = self.w3.eth.wait_for_transaction_receipt(
                tx_hash,
                timeout=300  # 5 minutes timeout
            )
            
            # Parse result
            confirmed = receipt['status'] == 1
            
            result = {
                'success': confirmed,
                'tx_hash': tx_hash_hex,
                'gas_used': receipt['gasUsed'],
                'block_number': receipt['blockNumber'],
                'network': 'Sepolia Testnet',
                'explorer_url': f"https://sepolia.etherscan.io/tx/{tx_hash_hex}"
            }
            
            if confirmed:
                result['message'] = "Bill generated successfully on blockchain!"
            else:
                result['message'] = "Transaction failed - bill not recorded"
            
            return result
            
        except Exception as e:
            return {
                'success': False,
                'error': str(e),
                'message': f"Failed to generate bill: {str(e)}"
            }
    
    def get_bill(self, bill_id):
        """Get bill details from blockchain"""
        try:
            bill = self.contract.functions.getBill(int(bill_id)).call()
            
            return {
                'success': True,
                'bill_id': bill[0],
                'user_address': bill[1],
                'bill_amount': bill[2],
                'kwh_consumed': bill[3],
                'rate_per_unit': bill[4],
                'generated_at': bill[5],
                'is_paid': bill[6],
                'paid_at': bill[7]
            }
        except Exception as e:
            return {
                'success': False,
                'error': str(e)
            }
    
    def get_user_bills(self, user_address):
        """Get all bill IDs for a user"""
        try:
            user_address = Web3.to_checksum_address(user_address)
            bill_ids = self.contract.functions.getUserBills(user_address).call()
            
            return {
                'success': True,
                'bill_ids': bill_ids
            }
        except Exception as e:
            return {
                'success': False,
                'error': str(e)
            }
    
    def get_user_pending_amount(self, user_address):
        """Get user's total pending bill amount"""
        try:
            user_address = Web3.to_checksum_address(user_address)
            pending = self.contract.functions.getUserPendingAmount(user_address).call()
            
            return {
                'success': True,
                'pending_amount': pending
            }
        except Exception as e:
            return {
                'success': False,
                'error': str(e)
            }
    
    def mark_bill_paid(self, bill_id):
        """Mark a bill as paid on blockchain"""
        try:
            function_call = self.contract.functions.markBillAsPaid(int(bill_id))
            
            gas = self.estimate_gas(function_call)
            gas_price = self.w3.eth.gas_price
            nonce = self.get_account_nonce()
            
            tx = function_call.build_transaction({
                'from': self.wallet_address,
                'gas': gas,
                'gasPrice': gas_price,
                'nonce': nonce,
                'chainId': 11155111
            })
            
            signed_tx = self.w3.eth.account.sign_transaction(
                tx,
                private_key=self.private_key
            )
            
            tx_hash = self.w3.eth.send_raw_transaction(signed_tx.raw_transaction)
            tx_hash_hex = tx_hash.hex()
            
            receipt = self.w3.eth.wait_for_transaction_receipt(
                tx_hash,
                timeout=300
            )
            
            confirmed = receipt['status'] == 1
            
            return {
                'success': confirmed,
                'tx_hash': tx_hash_hex,
                'block_number': receipt['blockNumber'],
                'explorer_url': f"https://sepolia.etherscan.io/tx/{tx_hash_hex}"
            }
            
        except Exception as e:
            return {
                'success': False,
                'error': str(e)
            }
