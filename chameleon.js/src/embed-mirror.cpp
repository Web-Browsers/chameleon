#include "embed-xul.h"
static std::unordered_map<std::string, std::string> g_mirrorImgCache;
static std::unordered_map<std::string, std::string> g_mirrorCssCache;
void mirror_clear_caches() {
  g_mirrorImgCache.clear();
  g_mirrorCssCache.clear();
}

static void mirror_walk(nsINode* node,
                        nsTArray<RefPtr<mozilla::dom::Element>>& imgs,
                        nsTArray<RefPtr<mozilla::dom::Element>>& canvases) {
  using namespace mozilla::dom;
  for (nsIContent* c = node->GetFirstChild(); c; c = c->GetNextSibling()) {
    if (!c->IsElement()) continue;
    Element* el = c->AsElement();
    if (el->IsHTMLElement()) {
      nsAtom* tag = el->NodeInfo()->NameAtom();
      if (tag == nsGkAtoms::script || tag == nsGkAtoms::noscript ||
          tag == nsGkAtoms::style || tag == nsGkAtoms::link ||
          tag == nsGkAtoms::_template) {
        continue;
      }
      if (tag == nsGkAtoms::img) {
        imgs.AppendElement(el);
        continue;
      }
      if (tag == nsGkAtoms::canvas) {
        canvases.AppendElement(el);
        continue;
      }
      if (tag == nsGkAtoms::iframe) {
        if (Document* cd = el->OwnerDoc()->GetSubDocumentFor(el)) {
          bool same = false;
          el->NodePrincipal()->Equals(cd->NodePrincipal(), &same);
          if (same) {
            if (Element* de = cd->GetDocumentElement()) {
              mirror_walk(de, imgs, canvases);
            }
          }
        }
        continue;
      }
    }
    if (ShadowRoot* sr = el->GetShadowRootForBindings()) {
      mirror_walk(sr, imgs, canvases);
    }
    mirror_walk(el, imgs, canvases);
  }
}

char* mirror_collect_images() {
  using namespace mozilla;
  using mozilla::dom::Document;
  if (!g_docShell) return strdup("[]");
  PresShell* ps = g_docShell->GetPresShell();
  if (!ps) return strdup("[]");
  Document* doc = ps->GetDocument();
  if (!doc) return strdup("[]");

  nsCOMPtr<imgITools> imgTools = do_GetService("@mozilla.org/image/tools;1");
  if (!imgTools) return strdup("[]");

  nsTArray<RefPtr<mozilla::dom::Element>> imgEls, cvEls;
  if (mozilla::dom::Element* root = doc->GetDocumentElement()) {
    mirror_walk(root, imgEls, cvEls);
  }
  uint32_t count = imgEls.Length();

  nsCString json;
  json.Append('[');
  for (uint32_t i = 0; i < count; i++) {
    if (i) json.Append(',');
    nsCString dataUrl;
    nsCOMPtr<nsIImageLoadingContent> ilc = do_QueryInterface(imgEls[i]);
    if (ilc) {
      nsCOMPtr<imgIRequest> req;
      ilc->GetRequest(nsIImageLoadingContent::CURRENT_REQUEST,
                      getter_AddRefs(req));
      if (req) {
        std::string key;
        if (nsCOMPtr<nsIURI> uri = req->GetURI()) {
          nsAutoCString spec;
          uri->GetSpec(spec);
          key.assign(spec.get(), spec.Length());
          auto it = g_mirrorImgCache.find(key);
          if (it != g_mirrorImgCache.end()) {
            json.Append('"');
            json.Append(it->second.c_str());
            json.Append('"');
            continue;
          }
        }
        nsCOMPtr<imgIContainer> container;
        req->GetImage(getter_AddRefs(container));
        if (container) {
          nsCOMPtr<nsIInputStream> stream;
          imgTools->EncodeImage(container, "image/png"_ns, u""_ns,
                                getter_AddRefs(stream));
          uint64_t avail64 = 0;
          if (stream) stream->Available(&avail64);
          if (avail64 == 0) {
            int32_t iw = 0, ih = 0;
            container->GetWidth(&iw);
            container->GetHeight(&ih);
            if (iw > 0 && ih > 0) {
              if (iw > 1024) iw = 1024;
              if (ih > 1024) ih = 1024;
              stream = nullptr;
              imgTools->EncodeScaledImage(container, "image/png"_ns, iw, ih,
                                          u""_ns, getter_AddRefs(stream));
              avail64 = 0;
              if (stream) stream->Available(&avail64);
            }
          }
          if (stream && avail64) {
            uint32_t avail =
                avail64 > 0xFFFFFFFFu ? 0xFFFFFFFFu : (uint32_t)avail64;
            nsAutoCString b64;
            if (NS_SUCCEEDED(Base64EncodeInputStream(stream, b64, avail))) {
              dataUrl.AssignLiteral("data:image/png;base64,");
              dataUrl.Append(b64);
            }
          }
        }
        if (!key.empty() && !dataUrl.IsEmpty()) {
          g_mirrorImgCache[key].assign(dataUrl.get(), dataUrl.Length());
        }
      }
    }
    json.Append('"');
    json.Append(dataUrl);
    json.Append('"');
  }
  json.Append(']');
  return strdup(json.get());
}

char* mirror_collect_css() {
  using namespace mozilla;
  using mozilla::dom::Document;
  if (!g_docShell) return strdup("[]");
  PresShell* ps = g_docShell->GetPresShell();
  if (!ps) return strdup("[]");
  Document* doc = ps->GetDocument();
  if (!doc) return strdup("[]");

  size_t count = doc->SheetCount();
  nsCString json;
  json.Append('[');
  for (size_t i = 0; i < count; i++) {
    if (i) json.Append(',');
    nsCString dataUrl;
    StyleSheet* sheet = doc->SheetAt(i);
    if (sheet && !sheet->Disabled()) {
      std::string key = std::to_string((uintptr_t)sheet);
      auto it = g_mirrorCssCache.find(key);
      if (it != g_mirrorCssCache.end()) {
        json.Append('"');
        json.Append(it->second.c_str());
        json.Append('"');
        continue;
      }
      if (ServoCSSRuleList* rules = sheet->GetCssRulesInternal()) {
        nsCString css;
        uint32_t n = rules->Length();
        for (uint32_t k = 0; k < n; k++) {
          if (css::Rule* rule = rules->GetRule(k)) {
            nsAutoCString t;
            rule->GetCssText(t);
            css.Append(t);
            css.Append('\n');
          }
        }
        if (!css.IsEmpty()) {
          nsAutoCString b64;
          if (NS_SUCCEEDED(Base64Encode(css.get(), css.Length(), b64))) {
            dataUrl.AssignLiteral("data:text/css;charset=utf-8;base64,");
            dataUrl.Append(b64);
          }
        }
      }
      if (!dataUrl.IsEmpty()) {
        g_mirrorCssCache[key].assign(dataUrl.get(), dataUrl.Length());
      }
    }
    json.Append('"');
    json.Append(dataUrl);
    json.Append('"');
  }
  json.Append(']');
  return strdup(json.get());
}

char* mirror_collect_canvases() {
  using namespace mozilla;
  using mozilla::dom::Document;
  using mozilla::dom::HTMLCanvasElement;
  if (!g_docShell) return strdup("[]");
  PresShell* ps = g_docShell->GetPresShell();
  if (!ps) return strdup("[]");
  Document* doc = ps->GetDocument();
  if (!doc) return strdup("[]");

  nsTArray<RefPtr<mozilla::dom::Element>> imgEls, cvEls;
  if (mozilla::dom::Element* root = doc->GetDocumentElement()) {
    mirror_walk(root, imgEls, cvEls);
  }
  uint32_t count = cvEls.Length();
  nsCString json;
  json.Append('[');
  for (uint32_t i = 0; i < count; i++) {
    if (i) json.Append(',');
    nsCString dataUrl;
    HTMLCanvasElement* canvas = HTMLCanvasElement::FromNodeOrNull(cvEls[i]);
    if (canvas) {
      RefPtr<gfx::SourceSurface> surf = canvas->GetSurfaceSnapshot();
      if (surf) {
        Maybe<nsTArray<uint8_t>> bytes = gfxUtils::EncodeSourceSurfaceAsBytes(
            surf, ImageType::PNG, u""_ns);
        if (bytes && !bytes->IsEmpty()) {
          nsAutoCString b64;
          if (NS_SUCCEEDED(Base64Encode((const char*)bytes->Elements(),
                                        bytes->Length(), b64))) {
            dataUrl.AssignLiteral("data:image/png;base64,");
            dataUrl.Append(b64);
          }
        }
      }
    }
    json.Append('"');
    json.Append(dataUrl);
    json.Append('"');
  }
  json.Append(']');
  return strdup(json.get());
}
