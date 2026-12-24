#pragma once
// A made-up QRIS for the simulators' pictures of the payment page. The kiosk firmware has no payment code of its own: the real one comes from the
// payment backend for each order. This one has valid QRIS framing and CRC, the merchant "WASHABLE DEMO - FAKE QR" and an all-zero account, so no
// payment app can pay it. tools/dashboard-shots/sheets.py fails a run if a published picture shows any other QR code.
// Only the simulators include this file; it is not part of any firmware.
static const char FAKE_QRIS[] =
  "00020101021126440014ID.CO.QRIS.WWW0215ID00000000000000303UMI5204721153033605802ID5923WASHABLE DEMO - FAKE QR6007JAKARTA61051011063047860";
