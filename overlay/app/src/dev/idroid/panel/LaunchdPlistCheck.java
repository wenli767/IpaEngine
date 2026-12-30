// SPDX-License-Identifier: GPL-3.0-or-later
package dev.idroid.panel;

import java.io.ByteArrayInputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import javax.xml.parsers.DocumentBuilderFactory;
import org.w3c.dom.Element;
import org.w3c.dom.Node;
import org.w3c.dom.NodeList;

/** Read-only minimum bplist/XML launchd dictionary check; no firmware/job writes. */
final class LaunchdPlistCheck {
    private LaunchdPlistCheck() { }

    static boolean valid(byte[] data, boolean original) {
        try {
            if (data.length >= 40 && matches(data, "bplist00"))
                return new Binary(data).hasJobs(original);
            if (data.length >= 5 && matches(data, "<?xml"))
                return xmlJobs(data, original);
        } catch (Exception malformed) {
            return false; // Corruption and unsupported encodings fail closed.
        }
        return false;
    }

    private static boolean matches(byte[] b, String prefix) {
        byte[] expected = prefix.getBytes(StandardCharsets.US_ASCII);
        if (b.length < expected.length) return false;
        for (int i = 0; i < expected.length; i++) if (b[i] != expected[i]) return false;
        return true;
    }

    private static boolean nativeJob(String key) {
        return !key.startsWith("/System/Library/LaunchDaemons/dev.idroid.");
    }

    private static boolean xmlJobs(byte[] bytes, boolean original) throws Exception {
        DocumentBuilderFactory f = DocumentBuilderFactory.newInstance();
        f.setXIncludeAware(false);
        f.setExpandEntityReferences(false);
        f.setFeature("http://xml.org/sax/features/external-general-entities", false);
        f.setFeature("http://xml.org/sax/features/external-parameter-entities", false);
        f.setFeature("http://apache.org/xml/features/nonvalidating/load-external-dtd", false);
        Element plist = f.newDocumentBuilder()
                .parse(new ByteArrayInputStream(bytes)).getDocumentElement();
        if (!"plist".equals(plist.getTagName())) return false;
        Element root = firstChild(plist, "dict");
        if (root == null) return false;
        Element jobs = dictionaryValue(root, "LaunchDaemons");
        if (jobs == null) return false;
        boolean found = false, nativeFound = false;
        for (Node n = jobs.getFirstChild(); n != null; n = n.getNextSibling()) {
            if (!(n instanceof Element) || !"key".equals(((Element) n).getTagName())) continue;
            Element next = nextElement(n);
            if (next == null || !"dict".equals(next.getTagName())) continue;
            found = true;
            if (nativeJob(n.getTextContent())) nativeFound = true;
        }
        return found && (!original || nativeFound);
    }

    private static Element firstChild(Element parent, String tag) {
        for (Node n = parent.getFirstChild(); n != null; n = n.getNextSibling())
            if (n instanceof Element && tag.equals(((Element) n).getTagName())) return (Element) n;
        return null;
    }

    private static Element nextElement(Node after) {
        for (Node n = after.getNextSibling(); n != null; n = n.getNextSibling())
            if (n instanceof Element) return (Element) n;
        return null;
    }

    private static Element dictionaryValue(Element dict, String key) {
        for (Node n = dict.getFirstChild(); n != null; n = n.getNextSibling()) {
            if (!(n instanceof Element) || !"key".equals(((Element) n).getTagName())) continue;
            Element value = nextElement(n);
            if (key.equals(n.getTextContent()) && value != null && "dict".equals(value.getTagName()))
                return value;
        }
        return null;
    }

    /** The top-level binary plist dictionary and its LaunchDaemons dictionary only.
     * Unrelated firmware object values are never traversed or copied. */
    private static final class Binary {
        final byte[] bytes;
        final int refs, offsets;
        final long objects, top, table;

        Binary(byte[] bytes) throws IOException {
            this.bytes = bytes;
            int trailer = bytes.length - 32;
            offsets = bytes[trailer + 6] & 255;
            refs = bytes[trailer + 7] & 255;
            objects = unsigned(trailer + 8, 8);
            top = unsigned(trailer + 16, 8);
            table = unsigned(trailer + 24, 8);
            if (offsets < 1 || offsets > 8 || refs < 1 || refs > 8 ||
                    objects < 1 || objects > bytes.length / offsets ||
                    top >= objects || table < 8 || table > trailer ||
                    objects > (trailer - table) / offsets)
                throw new IOException("invalid bplist offset table");
        }

        long unsigned(long position, int count) throws IOException {
            if (count < 1 || count > 8 || position < 0 ||
                    position > bytes.length - count) throw new IOException("invalid bplist range");
            long value = 0;
            for (int i = 0; i < count; i++)
                value = (value << 8) | (bytes[(int) position + i] & 255);
            if (value < 0) throw new IOException("bplist integer overflow");
            return value;
        }

        long at(long object) throws IOException {
            if (object < 0 || object >= objects) throw new IOException("invalid bplist object");
            long pos = unsigned(table + object * offsets, offsets);
            if (pos < 8 || pos >= table) throw new IOException("invalid object offset");
            return pos;
        }

        // {byte offset after header, count}; handle the standard extended-size integer.
        int[] field(long object, int kind) throws IOException {
            long pos = at(object);
            int head = (int) unsigned(pos, 1);
            if ((head >>> 4) != kind) throw new IOException("wrong bplist object kind");
            long count = head & 15;
            long body = pos + 1;
            if (count == 15) {
                int marker = (int) unsigned(body, 1);
                if ((marker >>> 4) != 1 || (marker & 15) > 3)
                    throw new IOException("unsupported bplist count");
                int width = 1 << (marker & 15);
                count = unsigned(body + 1, width);
                body += 1 + width;
            }
            if (count > Integer.MAX_VALUE || body > table)
                throw new IOException("oversized bplist entry");
            return new int[]{(int) body, (int) count};
        }

        long entry(long index) throws IOException {
            long pos = at(index);
            return unsigned(pos, 1) >>> 4;
        }

        String text(long object) throws IOException {
            int kind = (int) entry(object);
            if (kind != 5 && kind != 6) throw new IOException("non-string dictionary key");
            int[] part = field(object, kind);
            long bytesRequired = (long) part[1] * (kind == 5 ? 1 : 2);
            if (bytesRequired > table - part[0]) throw new IOException("truncated bplist string");
            return new String(bytes, part[0], (int) bytesRequired,
                    kind == 5 ? StandardCharsets.US_ASCII : StandardCharsets.UTF_16BE);
        }

        long reference(long position) throws IOException { return unsigned(position, refs); }

        long dictValue(long object, String key) throws IOException {
            int[] dict = field(object, 13);
            long len = (long) dict[1] * refs;
            if (len > (table - dict[0]) / 2) throw new IOException("truncated bplist dictionary");
            for (int i = 0; i < dict[1]; i++) {
                long k = reference(dict[0] + (long) i * refs);
                if (key.equals(text(k)))
                    return reference(dict[0] + len + (long) i * refs);
            }
            throw new IOException("missing LaunchDaemons");
        }

        boolean hasJobs(boolean original) throws IOException {
            long jobs = dictValue(top, "LaunchDaemons");
            int[] dict = field(jobs, 13);
            long len = (long) dict[1] * refs;
            if (dict[1] == 0 || len > (table - dict[0]) / 2)
                throw new IOException("empty or truncated LaunchDaemons");
            boolean nativeFound = false, validJob = false;
            for (int i = 0; i < dict[1]; i++) {
                String key = text(reference(dict[0] + (long) i * refs));
                long value = reference(dict[0] + len + (long) i * refs);
                if (entry(value) != 13) continue;
                validJob = true;
                if (nativeJob(key)) nativeFound = true;
            }
            return validJob && (!original || nativeFound);
        }
    }
}
