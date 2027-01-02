"""What a video is about, as far as code has to know it."""
import re

PROGRAMMING = re.compile(r"\b(?:program\w*|cod(?:e|es|ing|er|ers)|software|algorithms?|memory leaks?|pointers?|recursi\w+|binary search|arrays?|linked lists?|stack|heap|compil\w+|functions?|variables?|loops?|apis?|sql|databases?|git|cache|caching|javascript|typescript|python|java|c\+\+|c#|rust|html|css|react|docker|kubernetes|threads?|deadlocks?|mutex|bugs?|debug\w*|regex|malloc|null|segfault|garbage collect\w+|big o|servers?|network\w*|dns|http\w*|tcp|encrypt\w*|hash\w*|phishing|hack\w*|passwords?|cpus?|gpus?|operating systems?|linux)\b|\bnew and delete\b|\bdelete\b", re.I)
RATE = re.compile(r"\b(?:per|every|each|an?) (?:second|minute|hour|day|week|month|year)\b", re.I)


def programming(topic):
    """Whether code, memory and the like are the real thing here. A video about cars has no use for them."""
    return bool(PROGRAMMING.search(topic))


def climbing(topic, facts):
    """Whether something can pile up while a clock runs: in programs it nearly always does, elsewhere only if the facts say how fast."""
    return programming(topic) or bool(RATE.search(facts))
