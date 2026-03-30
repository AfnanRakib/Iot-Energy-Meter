// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

contract BillManager {
    // Bill structure
    struct Bill {
        uint256 billId;
        address userAddress;
        uint256 billAmount;           // in INR (stored as integer, divide by 100 for decimals)
        uint256 kwhConsumed;          // in kWh (stored as integer, divide by 1000 for decimals)
        uint256 ratePerUnit;          // INR per kWh (stored as integer, divide by 10 for decimals)
        uint256 generatedAt;          // timestamp
        bool isPaid;
        uint256 paidAt;               // timestamp of payment (0 if unpaid)
    }

    // Owner of contract
    address public owner;
    
    // Auto-incrementing bill ID
    uint256 public billCounter = 1;
    
    // Mapping of bill IDs to bills
    mapping(uint256 => Bill) public bills;
    
    // Mapping of user address to their bill IDs
    mapping(address => uint256[]) public userBills;
    
    // Events
    event BillGenerated(
        uint256 indexed billId,
        address indexed userAddress,
        uint256 billAmount,
        uint256 kwhConsumed,
        uint256 ratePerUnit,
        uint256 timestamp
    );
    
    event BillPaid(
        uint256 indexed billId,
        address indexed userAddress,
        uint256 amount,
        uint256 timestamp
    );
    
    // Modifiers
    modifier onlyOwner() {
        require(msg.sender == owner, "Only owner can call this function");
        _;
    }
    
    // Constructor
    constructor() {
        owner = msg.sender;
    }
    
    // Generate a new bill
    function generateBill(
        address userAddress,
        uint256 billAmount,
        uint256 kwhConsumed,
        uint256 ratePerUnit
    ) public onlyOwner returns (uint256) {
        require(userAddress != address(0), "Invalid user address");
        require(billAmount > 0, "Bill amount must be greater than 0");
        require(kwhConsumed > 0, "kWh consumed must be greater than 0");
        
        uint256 newBillId = billCounter;
        
        bills[newBillId] = Bill({
            billId: newBillId,
            userAddress: userAddress,
            billAmount: billAmount,
            kwhConsumed: kwhConsumed,
            ratePerUnit: ratePerUnit,
            generatedAt: block.timestamp,
            isPaid: false,
            paidAt: 0
        });
        
        userBills[userAddress].push(newBillId);
        billCounter++;
        
        emit BillGenerated(
            newBillId,
            userAddress,
            billAmount,
            kwhConsumed,
            ratePerUnit,
            block.timestamp
        );
        
        return newBillId;
    }
    
    // Mark bill as paid
    function markBillAsPaid(uint256 billId) public onlyOwner {
        require(bills[billId].generatedAt > 0, "Bill does not exist");
        require(!bills[billId].isPaid, "Bill is already paid");
        
        bills[billId].isPaid = true;
        bills[billId].paidAt = block.timestamp;
        
        emit BillPaid(
            billId,
            bills[billId].userAddress,
            bills[billId].billAmount,
            block.timestamp
        );
    }
    
    // Get bill details
    function getBill(uint256 billId) public view returns (Bill memory) {
        require(bills[billId].generatedAt > 0, "Bill does not exist");
        return bills[billId];
    }
    
    // Get user's bills
    function getUserBills(address userAddress) public view returns (uint256[] memory) {
        return userBills[userAddress];
    }
    
    // Get total bills generated
    function getTotalBillsCount() public view returns (uint256) {
        return billCounter - 1;
    }
    
    // Get user's pending bill amount
    function getUserPendingAmount(address userAddress) public view returns (uint256) {
        uint256[] memory userBillIds = userBills[userAddress];
        uint256 pendingAmount = 0;
        
        for (uint256 i = 0; i < userBillIds.length; i++) {
            Bill memory bill = bills[userBillIds[i]];
            if (!bill.isPaid) {
                pendingAmount += bill.billAmount;
            }
        }
        
        return pendingAmount;
    }
}
