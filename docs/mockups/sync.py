"""Copy mockup.css and mockup.js into every page, so each page also works on its own
(for viewers that do not load sibling files). Edit mockup.css / mockup.js, then run:
    python sync.py
"""
import glob, os, re

here = os.path.dirname(os.path.abspath(__file__))
read = lambda n: open(os.path.join(here, n), encoding='utf-8').read().rstrip('\n')
css, js = read('mockup.css'), read('mockup.js')

CSS_LINK = '<link rel="stylesheet" href="mockup.css">'
JS_LINK = '<script src="mockup.js"></script>'
CSS_BLOCK = re.compile(r'<style data-src="mockup\.css">.*?</style>', re.S)
JS_BLOCK = re.compile(r'<script data-src="mockup\.js">.*?</script>', re.S)

for path in sorted(glob.glob(os.path.join(here, '*.html'))):
    name = os.path.basename(path)
    text = open(path, encoding='utf-8').read()
    css_html = '<style data-src="mockup.css">\n' + css + '\n</style>'
    js_html = '<script data-src="mockup.js">\n' + js + '\n</script>'
    # use lambdas so backslashes in the CSS/JS are not read as regex escapes
    for link, block, html in ((CSS_LINK, CSS_BLOCK, css_html), (JS_LINK, JS_BLOCK, js_html)):
        if link in text:
            text = text.replace(link, html)
        else:
            text = block.sub(lambda m: html, text)
    open(path, 'w', encoding='utf-8').write(text)
    print('synced', name)
