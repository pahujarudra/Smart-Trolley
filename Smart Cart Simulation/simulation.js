import fetch from "node-fetch";
import readline from "readline";

// ====== CONFIG ======
const backendServer = "https://render-trolley.onrender.com";
const frontendUrl = "https://smart-trolley-ten.vercel.app";

// ====== STATE ======
let cart = [];
let sessionId = "";
let billId = "";
let paymentState = "NORMAL"; // NORMAL, WAITING_PAYMENT, SUCCESS

// ====== INPUT SETUP ======
const rl = readline.createInterface({
  input: process.stdin,
  output: process.stdout
});

function ask(q) {
  return new Promise(resolve => rl.question(q, ans => resolve(ans.trim())));
}

// ====== HELPERS ======
function showCart() {
  console.log("\n🧾 Current Cart:");
  if (cart.length === 0) {
    console.log("  (empty)");
  } else {
    let total = 0;
    cart.forEach((item, i) => {
      console.log(`  ${i + 1}. ${item.name} x${item.quantity} @ ₹${item.price}`);
      total += item.quantity * item.price;
    });
    console.log(`  💰 Total: ₹${total}\n`);
  }
}

async function addItem() {
  const name = await ask("Item name: ");
  const price = parseInt(await ask("Item price: "));
  const quantity = parseInt(await ask("Quantity: "));
  if (!name || !price || !quantity) {
    console.log("⚠️ Invalid input.");
    return;
  }

  const existing = cart.find(i => i.name === name);
  if (existing) {
    existing.quantity += quantity;
  } else {
    cart.push({ name, price, quantity });
  }

  showCart();
}

async function sendCartToServer() {
  if (cart.length === 0) {
    console.log("⚠️ Cart is empty!");
    return;
  }

  const total = cart.reduce((sum, i) => sum + i.quantity * i.price, 0);
  const payload = { items: cart, total, esp32_ip: "127.0.0.1" };

  console.log("📤 Sending cart to backend...");
  const res = await fetch(`${backendServer}/api/create-order`, {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(payload)
  });

  if (!res.ok) {
    console.log(`❌ Error: ${res.status}`);
    console.log(await res.text());
    return;
  }

  const data = await res.json();
  sessionId = data.sessionId;
  paymentState = "WAITING_PAYMENT";

  console.log("\n✅ Order created!");
  console.log(`🧾 Session ID: ${sessionId}`);
  console.log(`🔗 QR Payment Link: ${frontendUrl}/pay/${sessionId}\n`);
  pollPayment();
}

async function pollPayment() {
  console.log("⏳ Waiting for payment confirmation...\n");

  const interval = setInterval(async () => {
    const res = await fetch(`${backendServer}/api/session/${sessionId}`);
    if (!res.ok) {
      console.log(`❌ Polling error: ${res.status}`);
      return;
    }

    const data = await res.json();
    if (data.status === "paid") {
      clearInterval(interval);
      paymentState = "SUCCESS";
      billId = data.billId;
      console.log(`\n✅ Payment confirmed! Bill ID: ${billId}\n`);
      cart = [];
      sessionId = "";
      paymentState = "NORMAL";
      showCart();
    } else {
      console.log("⌛ Payment pending...");
    }
  }, 3000);
}

// ====== MAIN MENU ======
async function mainMenu() {
  while (true) {
    console.log("\n=== SMART CART SIMULATOR ===");
    console.log("1. Add Item");
    console.log("2. Show Cart");
    console.log("3. Pay (Lock Cart)");
    console.log("4. Exit");

    const choice = await ask("Choose: ");
    if (choice === "1") await addItem();
    else if (choice === "2") showCart();
    else if (choice === "3") await sendCartToServer();
    else if (choice === "4") break;
    else console.log("Invalid choice.");
  }

  rl.close();
}

mainMenu();
