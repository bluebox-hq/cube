BRAND=('#0052FF','#0033C8','#73A8FF','#2E7BFF')
AMBER=('#FF9F1C','#B86400','#FFD48A','#FFB547')
STEM='M262 272 L439 162 L439 652 L266 755 Q262 748 262 735 Z'
BOTTOM='M439 652 L640 737 L640 860 Q640 905 605 912 L287 778 Q271 770 266 755 Z'
TOP='M440 453 L615 341 L790 410 Q808 418 815 435 L640 542 Q636 530 610 520 Z'
RIGHT='M640 542 L815 435 Q818 442 818 452 L818 745 Q816 782 795 797 L630 907 Q640 890 640 860 Z'
VB='170 120 740 840'
def paths(p=BRAND, cls=('','','','')):
    s,b,t,r=p
    c=[f' class="{x}"' if x else '' for x in cls]
    return (f'<path{c[0]} d="{STEM}" fill="{s}"/><path{c[1]} d="{BOTTOM}" fill="{b}"/>'
            f'<path{c[3]} d="{RIGHT}" fill="{r}"/><path{c[2]} d="{TOP}" fill="{t}"/>')
def svg(h, p=BRAND):
    w=round(h*740/840)
    return f'<svg width="{w}" height="{h}" viewBox="{VB}" aria-hidden="true">{paths(p)}</svg>'
