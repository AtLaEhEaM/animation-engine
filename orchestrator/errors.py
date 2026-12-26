"""What a person or an agent is told when something they asked for is not done."""


class Refused(Exception):
    """The action is not possible. The message says why."""


class Missing(Refused):
    """There is no such job, file, chunk or drawing."""
