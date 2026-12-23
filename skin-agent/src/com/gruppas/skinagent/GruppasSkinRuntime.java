package com.gruppas.skinagent;

import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.lang.reflect.Constructor;
import java.lang.reflect.Method;
import java.net.HttpURLConnection;
import java.net.URL;
import java.net.URLEncoder;
import java.nio.charset.StandardCharsets;
import java.util.Collection;
import java.util.Locale;
import java.util.concurrent.ConcurrentHashMap;

/**
 * Boot-classpath runtime helper for Gruppas Skin Agent.
 * Uses only java.base APIs so it works across Vanilla, Fabric, Forge, and NeoForge (Java 8 - 25).
 */
public final class GruppasSkinRuntime {

    private static final String HAS_JOINED_ENDPOINT =
            "https://gruppasrp.pp.ua/account/yggdrasil/sessionserver/session/minecraft/hasJoined?username=";
    private static final long POSITIVE_TTL_MS = 60_000L;
    private static final long NEGATIVE_TTL_MS = 30_000L;

    private static final ConcurrentHashMap<String, CachedEntry> CACHE = new ConcurrentHashMap<String, CachedEntry>();

    private static final class CachedEntry {
        final String value;
        final String signature;
        final long fetchedAt;

        CachedEntry(String value, String signature, long fetchedAt) {
            this.value = value;
            this.signature = signature;
            this.fetchedAt = fetchedAt;
        }
    }

    private GruppasSkinRuntime() {}

    public static Object resolvePacked(Object profileObj, Object origPropObj) {
        if (profileObj == null) {
            return origPropObj;
        }
        try {
            String username = extractProfileName(profileObj);
            if (username == null || username.isEmpty()) {
                return origPropObj;
            }
            CachedEntry entry = getOrFetch(username);
            if (entry != null && entry.value != null && !entry.value.isEmpty()) {
                Object prop = createProperty(profileObj.getClass().getClassLoader(), entry.value, entry.signature);
                if (prop != null) {
                    return prop;
                }
            }
        } catch (Throwable ignored) {
        }
        return origPropObj;
    }

    public static void injectLegacyProfile(Object profileObj) {
        if (profileObj == null) {
            return;
        }
        try {
            String username = extractProfileName(profileObj);
            if (username == null || username.isEmpty()) {
                return;
            }
            CachedEntry entry = getOrFetch(username);
            if (entry == null || entry.value == null || entry.value.isEmpty()) {
                return;
            }
            Object propMap = extractPropertiesMap(profileObj);
            if (propMap == null) {
                return;
            }
            Object prop = createProperty(profileObj.getClass().getClassLoader(), entry.value, entry.signature);
            if (prop == null) {
                return;
            }
            Method removeAll = propMap.getClass().getMethod("removeAll", Object.class);
            removeAll.invoke(propMap, "textures");
            Method put = propMap.getClass().getMethod("put", Object.class, Object.class);
            put.invoke(propMap, "textures", prop);
        } catch (Throwable ignored) {
        }
    }

    private static CachedEntry getOrFetch(String username) {
        String key = username.trim().toLowerCase(Locale.ROOT);
        if (key.length() < 3 || key.length() > 16) {
            return null;
        }
        long now = System.currentTimeMillis();
        CachedEntry cur = CACHE.get(key);
        if (cur != null) {
            long ttl = (cur.value != null) ? POSITIVE_TTL_MS : NEGATIVE_TTL_MS;
            if ((now - cur.fetchedAt) < ttl) {
                return cur;
            }
        }
        CachedEntry fresh = fetchHasJoined(username.trim());
        CACHE.put(key, fresh);
        return fresh;
    }

    private static CachedEntry fetchHasJoined(String username) {
        long now = System.currentTimeMillis();
        HttpURLConnection conn = null;
        try {
            String urlStr = HAS_JOINED_ENDPOINT + URLEncoder.encode(username, "UTF-8");
            URL url = new URL(urlStr);
            conn = (HttpURLConnection) url.openConnection();
            conn.setRequestMethod("GET");
            conn.setConnectTimeout(1500);
            conn.setReadTimeout(1500);
            conn.setRequestProperty("Accept", "application/json");
            conn.setRequestProperty("User-Agent", "GruppasSkinAgent/1.0");

            int code = conn.getResponseCode();
            if (code != 200) {
                return new CachedEntry(null, null, now);
            }

            InputStream in = conn.getInputStream();
            ByteArrayOutputStream baos = new ByteArrayOutputStream();
            byte[] buf = new byte[2048];
            int n;
            while ((n = in.read(buf)) != -1) {
                baos.write(buf, 0, n);
            }
            in.close();

            String json = new String(baos.toByteArray(), StandardCharsets.UTF_8);
            String val = extractJsonString(json, "value");
            String sig = extractJsonString(json, "signature");
            if (val != null && !val.isEmpty()) {
                return new CachedEntry(val, sig, now);
            }
        } catch (Throwable ignored) {
        } finally {
            if (conn != null) {
                conn.disconnect();
            }
        }
        return new CachedEntry(null, null, now);
    }

    private static String extractProfileName(Object profileObj) {
        Class<?> cls = profileObj.getClass();
        for (String mName : new String[]{"getName", "name"}) {
            try {
                Method m = cls.getMethod(mName);
                Object res = m.invoke(profileObj);
                if (res instanceof String) {
                    return (String) res;
                }
            } catch (Throwable ignored) {
            }
        }
        return null;
    }

    private static Object extractPropertiesMap(Object profileObj) {
        Class<?> cls = profileObj.getClass();
        for (String mName : new String[]{"getProperties", "properties"}) {
            try {
                Method m = cls.getMethod(mName);
                return m.invoke(profileObj);
            } catch (Throwable ignored) {
            }
        }
        return null;
    }

    private static Object createProperty(ClassLoader loader, String value, String signature) {
        try {
            Class<?> propCls = Class.forName("com.mojang.authlib.properties.Property", false, loader);
            if (signature != null && !signature.isEmpty()) {
                Constructor<?> c3 = propCls.getConstructor(String.class, String.class, String.class);
                return c3.newInstance("textures", value, signature);
            }
            Constructor<?> c2 = propCls.getConstructor(String.class, String.class);
            return c2.newInstance("textures", value);
        } catch (Throwable ignored) {
            return null;
        }
    }

    private static String extractJsonString(String json, String key) {
        if (json == null || key == null) return null;
        String token = "\"" + key + "\"";
        int idx = json.indexOf(token);
        if (idx < 0) return null;
        int colon = json.indexOf(':', idx + token.length());
        if (colon < 0) return null;
        int startQuote = json.indexOf('"', colon + 1);
        if (startQuote < 0) return null;
        StringBuilder sb = new StringBuilder();
        for (int i = startQuote + 1; i < json.length(); i++) {
            char ch = json.charAt(i);
            if (ch == '"') {
                return sb.toString();
            }
            if (ch == '\\' && i + 1 < json.length()) {
                char next = json.charAt(++i);
                if (next == 'u' && i + 4 < json.length()) {
                    try {
                        sb.append((char) Integer.parseInt(json.substring(i + 1, i + 5), 16));
                        i += 4;
                        continue;
                    } catch (NumberFormatException ignored) {
                    }
                }
                sb.append(next);
            } else {
                sb.append(ch);
            }
        }
        return null;
    }
}
