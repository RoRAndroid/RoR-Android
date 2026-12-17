package org.rorandroid.drive;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Context;
import android.content.DialogInterface;
import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;
import android.text.InputType;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.Window;
import android.view.WindowManager;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputMethodManager;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.TextView;

import java.io.BufferedInputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;

public class NetHelper {
    public static volatile long dlCurBytes = 0;
    public static volatile long dlTotalBytes = 0;

    public static native void nativeOnTextInput(int reqId, String text);

    public static void showTextInput(final Activity act, final int reqId, final String title,
                                     final String initial, final boolean isPassword, final boolean numeric) {
        if (act == null) return;
        act.runOnUiThread(new Runnable() {
            @Override
            public void run() {
                try {
                    final float d = act.getResources().getDisplayMetrics().density;
                    final EditText et = new EditText(act);
                    et.setSingleLine(true);
                    int itype = InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS;
                    if (numeric) itype = InputType.TYPE_CLASS_NUMBER;
                    else if (isPassword) itype = InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_PASSWORD;
                    et.setInputType(itype);
                    et.setTextColor(Color.WHITE);
                    et.setHintTextColor(0xFF8899AA);
                    et.setHint("Type here...");
                    et.setTextSize(TypedValue.COMPLEX_UNIT_SP, 16);

                    GradientDrawable bg = new GradientDrawable();
                    bg.setColor(0xFF121B28);
                    bg.setStroke((int) Math.max(2, 1.5f * d), 0xFF38B6FF);
                    bg.setCornerRadius(6 * d);
                    et.setBackground(bg);
                    int ep = (int) (10 * d);
                    et.setPadding(ep, ep, ep, ep);

                    if (initial != null && !initial.isEmpty()) {
                        et.setText(initial);
                        et.setSelection(initial.length());
                    }
                    et.setImeOptions(EditorInfo.IME_ACTION_DONE | EditorInfo.IME_FLAG_NO_FULLSCREEN | EditorInfo.IME_FLAG_NO_EXTRACT_UI);

                    FrameLayout box = new FrameLayout(act);
                    int pad = (int) (14 * d);
                    box.setPadding(pad, (int) (6 * d), pad, (int) (4 * d));
                    box.addView(et);

                    AlertDialog.Builder b = new AlertDialog.Builder(act, android.R.style.Theme_DeviceDefault_Dialog_Alert);
                    b.setTitle(title != null ? title : "Input");
                    b.setView(box);
                    b.setPositiveButton("OK", new DialogInterface.OnClickListener() {
                        @Override
                        public void onClick(DialogInterface dlg, int w) {
                            nativeOnTextInput(reqId, et.getText().toString());
                        }
                    });
                    b.setNeutralButton("Clear", new DialogInterface.OnClickListener() {
                        @Override
                        public void onClick(DialogInterface dlg, int w) {
                            nativeOnTextInput(reqId, "");
                        }
                    });
                    b.setNegativeButton("Cancel", new DialogInterface.OnClickListener() {
                        @Override
                        public void onClick(DialogInterface dlg, int w) {
                            dlg.dismiss();
                        }
                    });
                    final AlertDialog dlg = b.create();
                    et.setOnEditorActionListener(new TextView.OnEditorActionListener() {
                        @Override
                        public boolean onEditorAction(TextView v, int actionId, KeyEvent event) {
                            if (actionId == EditorInfo.IME_ACTION_DONE ||
                                (event != null && event.getKeyCode() == KeyEvent.KEYCODE_ENTER && event.getAction() == KeyEvent.ACTION_DOWN)) {
                                nativeOnTextInput(reqId, et.getText().toString());
                                dlg.dismiss();
                                return true;
                            }
                            return false;
                        }
                    });
                    Window win = dlg.getWindow();
                    if (win != null) {
                        win.setGravity(Gravity.TOP | Gravity.CENTER_HORIZONTAL);
                        WindowManager.LayoutParams lp = win.getAttributes();
                        lp.y = (int) (6 * d);
                        win.setAttributes(lp);
                        win.setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_STATE_ALWAYS_VISIBLE |
                                             WindowManager.LayoutParams.SOFT_INPUT_ADJUST_PAN);
                    }
                    dlg.show();
                    et.post(new Runnable() {
                        @Override
                        public void run() {
                            et.requestFocus();
                            InputMethodManager imm = (InputMethodManager) act.getSystemService(Context.INPUT_METHOD_SERVICE);
                            if (imm != null) imm.showSoftInput(et, InputMethodManager.SHOW_IMPLICIT);
                        }
                    });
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
