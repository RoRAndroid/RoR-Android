package org.rorandroid.drive;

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
