package org.rorandroid.drive;

import android.app.Activity;
import android.content.Context;
import android.graphics.Color;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.GradientDrawable;
import android.text.Editable;
import android.text.InputType;
import android.text.TextWatcher;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputMethodManager;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.PopupWindow;
import android.widget.TextView;

import java.io.BufferedInputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.util.ArrayList;

public class NetHelper {
    public static volatile long dlCurBytes = 0;
    public static volatile long dlTotalBytes = 0;

    private static final ArrayList<String> sQueue = new ArrayList<String>();
    private static PopupWindow sPopup = null;
    private static LinearLayout sBar = null;
    private static EditText sEdit = null;
    private static Button sBtnOk = null;
    private static Button sBtnCancel = null;
    private static int sCurReqId = 0;
    private static boolean sSuppressWatch = false;
    private static boolean sDismissInternal = false;

    private static void pushEvent(int reqId, boolean submit, String text) {
        synchronized (sQueue) {
            sQueue.add(reqId + ":" + (submit ? "1" : "0") + ":" + (text != null ? text : ""));
        }
    }

    public static String[] pollTextEvents() {
        synchronized (sQueue) {
            if (sQueue.isEmpty()) return null;
            String[] out = sQueue.toArray(new String[0]);
            sQueue.clear();
            return out;
        }
    }

    private static void ensurePopup(final Activity act) {
        if (sPopup != null) return;
        final float d = act.getResources().getDisplayMetrics().density;

        sBar = new LinearLayout(act);
        sBar.setOrientation(LinearLayout.HORIZONTAL);
        sBar.setGravity(Gravity.CENTER_VERTICAL);
        int bp = (int) (6 * d);
        sBar.setPadding(bp, bp, bp, bp);

        GradientDrawable barBg = new GradientDrawable();
        barBg.setColor(0xF5101824);
        barBg.setStroke((int) Math.max(2, 2.0f * d), 0xFF38B6FF);
        barBg.setCornerRadius(6 * d);
        sBar.setBackground(barBg);

        sEdit = new EditText(act);
        sEdit.setSingleLine(true);
        sEdit.setTextColor(Color.WHITE);
        sEdit.setHintTextColor(0xFF88A0B8);
        sEdit.setGravity(Gravity.CENTER_VERTICAL);
        sEdit.setPadding((int) (10 * d), (int) (4 * d), (int) (10 * d), (int) (4 * d));
        GradientDrawable edBg = new GradientDrawable();
        edBg.setColor(0xFF192434);
        edBg.setStroke((int) Math.max(1, 1.0f * d), 0xFF4C6B8A);
        edBg.setCornerRadius(4 * d);
        sEdit.setBackground(edBg);

        sEdit.addTextChangedListener(new TextWatcher() {
            @Override public void beforeTextChanged(CharSequence s, int start, int count, int after) {}
            @Override public void onTextChanged(CharSequence s, int start, int before, int count) {}
            @Override public void afterTextChanged(Editable s) {
                if (!sSuppressWatch && sCurReqId == 6) {
                    pushEvent(6, false, s.toString());
                }
            }
        });

        sEdit.setOnEditorActionListener(new TextView.OnEditorActionListener() {
            @Override
            public boolean onEditorAction(TextView v, int actionId, KeyEvent event) {
                if (actionId == EditorInfo.IME_ACTION_DONE ||
                    actionId == EditorInfo.IME_ACTION_SEARCH ||
                    actionId == EditorInfo.IME_ACTION_SEND ||
                    (event != null && event.getKeyCode() == KeyEvent.KEYCODE_ENTER && event.getAction() == KeyEvent.ACTION_DOWN)) {
                    if (sCurReqId > 0) {
                        pushEvent(sCurReqId, true, sEdit.getText().toString());
                        dismissPopupInternal(act);
                    }
                    return true;
                }
                return false;
            }
        });

        sBtnOk = new Button(act);
        sBtnOk.setText("OK");
        sBtnOk.setTextColor(Color.WHITE);
        sBtnOk.setAllCaps(false);
        sBtnOk.setPadding((int) (14 * d), 0, (int) (14 * d), 0);
        GradientDrawable okBg = new GradientDrawable();
        okBg.setColor(0xFF1F7A4C);
        okBg.setCornerRadius(4 * d);
        sBtnOk.setBackground(okBg);
        sBtnOk.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                if (sCurReqId > 0) {
                    pushEvent(sCurReqId, true, sEdit.getText().toString());
                    dismissPopupInternal(act);
                }
            }
        });

        sBtnCancel = new Button(act);
        sBtnCancel.setText("X");
        sBtnCancel.setTextColor(Color.WHITE);
        sBtnCancel.setPadding((int) (12 * d), 0, (int) (12 * d), 0);
        GradientDrawable cBg = new GradientDrawable();
        cBg.setColor(0xFF7A2828);
        cBg.setCornerRadius(4 * d);
        sBtnCancel.setBackground(cBg);
        sBtnCancel.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                pushEvent(0, true, "");
                dismissPopupInternal(act);
            }
        });

        LinearLayout.LayoutParams elp = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 1.0f);
        sBar.addView(sEdit, elp);
        LinearLayout.LayoutParams blp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.MATCH_PARENT);
        blp.leftMargin = (int) (6 * d);
        sBar.addView(sBtnOk, blp);
        LinearLayout.LayoutParams clp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.MATCH_PARENT);
        clp.leftMargin = (int) (6 * d);
        sBar.addView(sBtnCancel, clp);

        sPopup = new PopupWindow(sBar, 400, 80, true);
        sPopup.setBackgroundDrawable(new ColorDrawable(Color.TRANSPARENT));
        sPopup.setOutsideTouchable(true);
        sPopup.setInputMethodMode(PopupWindow.INPUT_METHOD_NEEDED);
        sPopup.setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_STATE_ALWAYS_VISIBLE |
                                WindowManager.LayoutParams.SOFT_INPUT_ADJUST_NOTHING);
        sPopup.setOnDismissListener(new PopupWindow.OnDismissListener() {
            @Override
            public void onDismiss() {
                if (!sDismissInternal && sCurReqId != 0) {
                    sCurReqId = 0;
                    pushEvent(0, true, "");
                }
                sDismissInternal = false;
            }
        });
    }

    private static void dismissPopupInternal(Activity act) {
        if (sEdit != null) {
            InputMethodManager imm = (InputMethodManager) act.getSystemService(Context.INPUT_METHOD_SERVICE);
            if (imm != null) imm.hideSoftInputFromWindow(sEdit.getWindowToken(), 0);
        }
        sCurReqId = 0;
        if (sPopup != null && sPopup.isShowing()) {
            sDismissInternal = true;
            try { sPopup.dismiss(); } catch (Throwable ignored) {}
            sDismissInternal = false;
        }
    }

    public static void syncTextBar(final Activity act, final boolean visible,
                                   final int x, final int y, final int w, final int h,
                                   final int reqId, final String hint, final String text,
                                   final boolean forceSetText, final boolean focusNow,
                                   final boolean isPassword, final boolean numeric, final boolean showButtons) {
        if (act == null) return;
        act.runOnUiThread(new Runnable() {
            @Override
            public void run() {
                try {
                    ensurePopup(act);
                    if (!visible) {
                        dismissPopupInternal(act);
                        return;
                    }

                    final float d = act.getResources().getDisplayMetrics().density;
                    int pw = Math.max((int) (260 * d), w);
                    int ph = Math.max((int) (50 * d), h + (int) (10 * d));
                    boolean reqChanged = (sCurReqId != reqId);
                    sCurReqId = reqId;

                    sEdit.setTextSize(TypedValue.COMPLEX_UNIT_PX, Math.max(18.0f, ph * 0.42f));
                    sBtnOk.setTextSize(TypedValue.COMPLEX_UNIT_PX, Math.max(16.0f, ph * 0.34f));
                    sBtnCancel.setTextSize(TypedValue.COMPLEX_UNIT_PX, Math.max(16.0f, ph * 0.34f));
                    sBtnOk.setText(reqId == 7 ? "SEND" : (reqId == 6 ? "SEARCH" : "OK"));
                    sBtnOk.setVisibility(showButtons ? View.VISIBLE : View.GONE);
                    sBtnCancel.setVisibility(showButtons ? View.VISIBLE : View.GONE);

                    if (reqChanged || forceSetText || !sPopup.isShowing()) {
                        int itype = InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS;
                        if (numeric) itype = InputType.TYPE_CLASS_NUMBER;
                        else if (isPassword) itype = InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_PASSWORD;
                        sEdit.setInputType(itype);
                        sEdit.setImeOptions((reqId == 6 ? EditorInfo.IME_ACTION_SEARCH : EditorInfo.IME_ACTION_DONE)
                                | EditorInfo.IME_FLAG_NO_FULLSCREEN | EditorInfo.IME_FLAG_NO_EXTRACT_UI);
                        sEdit.setHint(hint != null ? hint : "");

                        sSuppressWatch = true;
                        String cur = text != null ? text : "";
                        sEdit.setText(cur);
                        sEdit.setSelection(cur.length());
                        sSuppressWatch = false;
                    }

                    View decor = act.getWindow() != null ? act.getWindow().getDecorView() : null;
                    if (decor == null || decor.getWindowToken() == null) return;

                    if (!sPopup.isShowing()) {
                        sPopup.setWidth(pw);
                        sPopup.setHeight(ph);
                        sPopup.showAtLocation(decor, Gravity.TOP | Gravity.LEFT, x, y);
                    } else {
                        sPopup.update(x, y, pw, ph);
                    }

                    if (focusNow) {
                        sEdit.post(new Runnable() {
                            @Override
                            public void run() {
                                sEdit.requestFocus();
                                InputMethodManager imm = (InputMethodManager) act.getSystemService(Context.INPUT_METHOD_SERVICE);
                                if (imm != null) imm.showSoftInput(sEdit, InputMethodManager.SHOW_IMPLICIT);
                            }
                        });
                    }
                } catch (Throwable ignored) {}
            }
        });
    }

    private static HttpURLConnection openFollowRedirects(String urlStr) throws Exception {
        String cur = urlStr;
        for (int hop = 0; hop < 8; hop++) {
            HttpURLConnection c = (HttpURLConnection) new URL(cur).openConnection();
            c.setInstanceFollowRedirects(false);
            c.setConnectTimeout(15000);
            c.setReadTimeout(30000);
            c.setRequestProperty("User-Agent", "Rigs of Rods Client/2026.01");
            int code = c.getResponseCode();
            if (code == 301 || code == 302 || code == 303 || code == 307 || code == 308) {
                String loc = c.getHeaderField("Location");
                c.disconnect();
                if (loc == null || loc.isEmpty()) throw new Exception("Empty redirect");
                cur = new URL(new URL(cur), loc).toString();
                continue;
            }
            if (code != 200) {
                c.disconnect();
                throw new Exception("HTTP " + code);
            }
            return c;
        }
        throw new Exception("Too many redirects");
    }

    public static String httpGet(String urlStr) {
        HttpURLConnection c = null;
        try {
            c = openFollowRedirects(urlStr);
            InputStream in = new BufferedInputStream(c.getInputStream());
            ByteArrayOutputStream bos = new ByteArrayOutputStream();
            byte[] buf = new byte[16384];
            int n;
            while ((n = in.read(buf)) >= 0) {
                if (n > 0) bos.write(buf, 0, n);
            }
            in.close();
            return "OK:" + bos.toString("UTF-8");
        } catch (Throwable e) {
            return "ERR:" + e.toString();
        } finally {
            if (c != null) c.disconnect();
        }
    }

    public static String downloadFile(String urlStr, String destPath) {
        dlCurBytes = 0;
        dlTotalBytes = 0;
        HttpURLConnection c = null;
        File part = new File(destPath + ".part");
        File dst = new File(destPath);
        try {
            if (dst.getParentFile() != null) dst.getParentFile().mkdirs();
            c = openFollowRedirects(urlStr);
            long len = c.getContentLengthLong();
            if (len > 0) dlTotalBytes = len;
            InputStream in = new BufferedInputStream(c.getInputStream());
            FileOutputStream fos = new FileOutputStream(part);
            byte[] buf = new byte[32768];
            long total = 0;
            int n;
            while ((n = in.read(buf)) >= 0) {
                if (n > 0) {
                    fos.write(buf, 0, n);
                    total += n;
                    dlCurBytes = total;
                }
            }
            fos.flush();
            fos.close();
            in.close();
            if (dst.exists()) dst.delete();
            if (!part.renameTo(dst)) throw new Exception("Rename failed");
            return "OK";
        } catch (Throwable e) {
            if (part.exists()) part.delete();
            return "ERR:" + e.toString();
        } finally {
            if (c != null) c.disconnect();
        }
    }


    public static long getCurBytes() { return dlCurBytes; }
    public static long getTotalBytes() { return dlTotalBytes; }
}
