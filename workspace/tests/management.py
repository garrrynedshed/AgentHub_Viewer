"""Browser acceptance check. Run with Python, Playwright, Edge and the workspace host."""
import json
import os
import ctypes
from ctypes import wintypes
from pathlib import Path
from tempfile import TemporaryDirectory
from shutil import copy2
from playwright.sync_api import sync_playwright, expect

hub = Path(__file__).resolve().parents[2]
ledger = Path(os.environ.get("AGENTHUB_PROJECT") or hub.with_name("SimulationDev_App")) / "dashboard/tokens.json"
origin = "http://127.0.0.1:46831"
with sync_playwright() as driver:
    browser = driver.chromium.launch(channel="msedge")
    page = browser.new_page()
    errors = []
    page.on("pageerror", lambda error: errors.append(str(error)))
    page.goto(origin + "/index.html")
    page.locator("#management-tab").click()
    expect(page.locator("#management-view")).to_be_visible()
    update = page.get_by_role("button", name="Update token usage", exact=True)
    expect(update).to_be_visible()
    before = json.loads(ledger.read_bytes())
    with page.expect_response(lambda r: r.url.endswith("/api/tokens") and r.request.method == "POST" and r.status != 409, timeout=310000) as result:
        update.click()
        expect(update).to_be_disabled()
        duplicate = page.evaluate("""async () => (await fetch('/api/tokens', {
          method: 'POST',headers: {'X-Hub-Action':'tokens'}})).status""")
        assert duplicate == 409, duplicate
    response = result.value
    assert response.ok, response.status
    expect(page.locator("#update-status")).to_have_text("Token usage updated.")
    after = json.loads(ledger.read_bytes())
    assert response.json() == after and after["asOfUtc"] != before["asOfUtc"]
    total = sum(t["total"] for t in after["tokens"] if t["total"] is not None)
    expect(page.locator("#token-total")).to_contain_text(f"{total:,}")
    expect(page.locator("#update-status")).to_have_text("Token usage updated.")
    print(f"PASS button capture, duplicate request 409, committed {total:,} at {after['asOfUtc']}")
    # Keep reads available to the watcher while Windows denies replacing the ledger.
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel.CreateFileW.argtypes = [wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD,
                                  ctypes.c_void_p, wintypes.DWORD, wintypes.DWORD, wintypes.HANDLE]
    kernel.CreateFileW.restype = wintypes.HANDLE
    kernel.CloseHandle.argtypes = [wintypes.HANDLE]
    handle = kernel.CreateFileW(str(ledger), 0x80000000, 1, None, 3, 0, None)
    assert handle != ctypes.c_void_p(-1).value, ctypes.get_last_error()
    try:
        update.click()
        expect(page.locator("#update-status")).to_contain_text("Previous snapshot retained",timeout=310000)
        assert after == json.loads(ledger.read_bytes())
        expect(update).to_be_enabled()
    finally:
        kernel.CloseHandle(handle)
    print("PASS real save failure retains dated snapshot and enables retry")
    page.route("**/api/tokens",lambda route: route.fulfill(status=503,body="SDK unavailable"))
    update.click()
    expect(page.locator("#update-status")).to_contain_text("SDK unavailable")
    expect(update).to_be_enabled()
    expect(page.locator("#token-total")).to_contain_text(f"{total:,}")
    assert after == json.loads(ledger.read_bytes())
    print("PASS simulated SDK failure retains result and enables retry")
    expect(page.locator("#workload-table .assignment-bar").first).to_be_visible(timeout=30000)
    expect(page.locator("#metrics .metric-ring")).to_have_count(4)
    dashboard = page.evaluate("window.officeSnapshot.dashboard")
    requirements = page.evaluate("window.officeSnapshot.requirements").copy()
    must = [r for r in requirements if r["priority"].lower()=="must"]
    eligible = sum(r["score"] >= dashboard["gate"] and r["blocker"].lower()=="none" for r in must)
    expect(page.locator("#metrics")).to_contain_text(f"{eligible} / {len(must)} at {dashboard['gate']} points")
    for owner in {t["owner"] for t in dashboard["tasks"]}:
        assigned = [t for t in dashboard["tasks"] if t["owner"]==owner]
        done = sum(t["status"]=="complete" for t in assigned)
        row = page.locator("#workload-table tr").filter(has=page.get_by_role("cell",name=owner,exact=True))
        expect(row.locator("td").nth(2)).to_have_text(f"{done} / {len(assigned)}")
        count = next((t["total"] for t in after["tokens"] if t["owner"]==owner),None)
        expect(row.locator("td").nth(3)).to_have_text(f"{count:,}" if count is not None else "Unknown")
    print("PASS rendered KPI rings and",page.locator("#workload-table .assignment-bar").count(),"agent bars")
    with TemporaryDirectory() as directory:
        root = Path(directory)
        for name in ["index.html","office-state.js","office.js","management.js","dashboard.js","styles.css"]:
            copy2(hub/name,root/name)
        page.goto((root/"index.html").as_uri()+"#management")
        expect(page.locator("#management-view")).to_be_visible()
        expect(page.locator("#update-usage")).to_be_hidden()
        expect(page.locator("#token-coverage")).to_contain_text("Snapshot")
        expect(page.locator("#token-total")).not_to_contain_text("Unknown")
        print("PASS portable dated snapshot",page.locator("#token-total").inner_text())
    assert not errors,errors
    browser.close()
