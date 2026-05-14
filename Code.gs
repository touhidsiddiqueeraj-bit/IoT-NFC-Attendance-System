/**
 * ╔══════════════════════════════════════════════════════════════╗
 * ║        NFC Attendance System — Google Apps Script            ║
 * ║                      Backend v1.0                            ║
 * ╠══════════════════════════════════════════════════════════════╣
 * ║  Setup:                                                       ║
 * ║   1. Open script.google.com → New Project                    ║
 * ║   2. Paste this code, save                                    ║
 * ║   3. Run  setupSheets()  once from the IDE                   ║
 * ║   4. Deploy → New Deployment → Web App                       ║
 * ║      Execute as: Me  |  Who has access: Anyone               ║
 * ║   5. Copy the deployment URL into the ESP8266 setup page     ║
 * ╚══════════════════════════════════════════════════════════════╝
 *
 *  Sheet structure created by setupSheets():
 *
 *  "Members" sheet
 *  ┌────────────────┬──────────────┬──────────┬────────────────┐
 *  │ Card UID       │ Name         │ Position │ Registered On  │
 *  └────────────────┴──────────────┴──────────┴────────────────┘
 *
 *  "Attendance" sheet
 *  ┌────────────────┬──────────────┬──────────┬──────────────────┐
 *  │ Timestamp      │ Card UID     │ Name     │ Position         │
 *  └────────────────┴──────────────┴──────────┴──────────────────┘
 *
 *  "Unknown Scans" sheet
 *  ┌────────────────┬──────────────┐
 *  │ Timestamp      │ Card UID     │
 *  └────────────────┴──────────────┘
 */

// ─── CONFIGURATION ────────────────────────────────────────────────────────────
const CONFIG = {
  timezone:       "Asia/Dhaka",          // Change if needed
  sheetMembers:   "Members",
  sheetAttendance:"Attendance",
  sheetUnknown:   "Unknown Scans",
};

// ─── ENTRY POINT ─────────────────────────────────────────────────────────────
function doGet(e) {
  try {
    const action = (e.parameter.action || "").toLowerCase();
    const uid    = (e.parameter.uid    || "").toUpperCase().trim();

    if (!uid)    return jsonResponse({ ok: false, error: "Missing uid" });
    if (!action) return jsonResponse({ ok: false, error: "Missing action" });

    switch (action) {
      case "register":   return handleRegister(uid);
      case "attendance": return handleAttendance(uid);
      default:           return jsonResponse({ ok: false, error: "Unknown action: " + action });
    }
  } catch (err) {
    console.error(err);
    return jsonResponse({ ok: false, error: err.message });
  }
}

// ─── REGISTER A NEW CARD ──────────────────────────────────────────────────────
/**
 * Adds the UID to the Members sheet if not already present.
 * Name/Position are left blank — the admin fills them in on the sheet.
 */
function handleRegister(uid) {
  const ss      = SpreadsheetApp.getActiveSpreadsheet();
  const sheet   = getOrCreateSheet(ss, CONFIG.sheetMembers);
  const members = getMembersMap(sheet);

  if (members[uid]) {
    return jsonResponse({ ok: true, status: "already_registered", uid });
  }

  const now = formattedNow();
  sheet.appendRow([uid, "", "", now]);

  // Highlight unfinished row in light yellow so admin notices it
  const lastRow = sheet.getLastRow();
  sheet.getRange(lastRow, 1, 1, 4).setBackground("#fff9c4");

  return jsonResponse({ ok: true, status: "registered", uid, timestamp: now });
}

// ─── LOG ATTENDANCE ───────────────────────────────────────────────────────────
function handleAttendance(uid) {
  const ss         = SpreadsheetApp.getActiveSpreadsheet();
  const mSheet     = getOrCreateSheet(ss, CONFIG.sheetMembers);
  const aSheet     = getOrCreateSheet(ss, CONFIG.sheetAttendance);
  const uSheet     = getOrCreateSheet(ss, CONFIG.sheetUnknown);
  const members    = getMembersMap(mSheet);
  const now        = formattedNow();

  if (!members[uid]) {
    // Unknown card – log separately
    uSheet.appendRow([now, uid]);
    return jsonResponse({ ok: true, status: "unknown_card", uid, timestamp: now });
  }

  const { name, position } = members[uid];
  aSheet.appendRow([now, uid, name, position]);

  return jsonResponse({ ok: true, status: "logged", uid, name, position, timestamp: now });
}

// ─── HELPERS ──────────────────────────────────────────────────────────────────

/** Returns a map of { uid: { name, position } } from the Members sheet */
function getMembersMap(sheet) {
  const data   = sheet.getDataRange().getValues();
  const result = {};
  for (let i = 1; i < data.length; i++) {   // skip header row
    const [uid, name, position] = data[i];
    if (uid) result[String(uid).toUpperCase().trim()] = {
      name:     name     || "",
      position: position || "",
    };
  }
  return result;
}

/** Gets a sheet by name, creates it with headers if it doesn't exist */
function getOrCreateSheet(ss, name) {
  let sheet = ss.getSheetByName(name);
  if (!sheet) {
    sheet = ss.insertSheet(name);
    const headers = {
      [CONFIG.sheetMembers]:    ["Card UID", "Name", "Position", "Registered On"],
      [CONFIG.sheetAttendance]: ["Timestamp", "Card UID", "Name", "Position"],
      [CONFIG.sheetUnknown]:    ["Timestamp", "Card UID"],
    };
    if (headers[name]) {
      sheet.appendRow(headers[name]);
      sheet.getRange(1, 1, 1, headers[name].length)
           .setFontWeight("bold")
           .setBackground("#263238")
           .setFontColor("#ffffff");
      sheet.setFrozenRows(1);
    }
  }
  return sheet;
}

/** Returns a formatted timestamp in the configured timezone */
function formattedNow() {
  return Utilities.formatDate(
    new Date(),
    CONFIG.timezone,
    "yyyy-MM-dd HH:mm:ss"
  );
}

/** Wraps a JS object as a JSON ContentService response */
function jsonResponse(obj) {
  return ContentService
    .createTextOutput(JSON.stringify(obj))
    .setMimeType(ContentService.MimeType.JSON);
}

// ─── ONE-TIME SETUP ───────────────────────────────────────────────────────────
/**
 * Run this ONCE from the Apps Script IDE before deploying.
 * Creates all three sheets with correct headers and formatting.
 */
function setupSheets() {
  const ss = SpreadsheetApp.getActiveSpreadsheet();
  getOrCreateSheet(ss, CONFIG.sheetMembers);
  getOrCreateSheet(ss, CONFIG.sheetAttendance);
  getOrCreateSheet(ss, CONFIG.sheetUnknown);

  // Auto-resize columns for readability
  [CONFIG.sheetMembers, CONFIG.sheetAttendance, CONFIG.sheetUnknown].forEach(name => {
    const sheet = ss.getSheetByName(name);
    if (sheet) sheet.autoResizeColumns(1, sheet.getLastColumn() || 4);
  });

  SpreadsheetApp.getUi().alert("✅ Sheets set up successfully! You can now deploy as a Web App.");
}

// ─── UTILITY: Get today's attendance summary (optional / manual use) ──────────
/**
 * Returns today's attendance as an array of rows.
 * Can be called from the Apps Script IDE to quickly check today's records.
 */
function getTodayAttendance() {
  const ss    = SpreadsheetApp.getActiveSpreadsheet();
  const sheet = ss.getSheetByName(CONFIG.sheetAttendance);
  if (!sheet) return [];

  const today = Utilities.formatDate(new Date(), CONFIG.timezone, "yyyy-MM-dd");
  const data  = sheet.getDataRange().getValues();
  const rows  = data.filter((row, i) => i > 0 && String(row[0]).startsWith(today));

  console.log("Today (" + today + "): " + rows.length + " records");
  rows.forEach(r => console.log(r.join(" | ")));
  return rows;
}
