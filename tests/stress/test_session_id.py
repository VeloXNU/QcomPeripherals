"""The Windows and UIKit clients must derive exactly the same public service."""
from pathlib import Path
import unittest
import uuid
from session_id import session_uuid


class SessionTest(unittest.TestCase):
    def test_leading_zero(self):
        label = '3c24c7cd-3837-48f6-b301-10aa'
        self.assertIn('@"'+label+'"', Path(__file__).with_name('Foreground.m').read_text())
        service = session_uuid('00214908')
        self.assertEqual(str(service), label+'00214908')
        self.assertEqual(str(uuid.UUID(int=service.int ^ 1)), label+'00214909')

    def test_full_uuid(self):
        value = uuid.uuid4()
        self.assertEqual(session_uuid(str(value)), value)

    def test_reject(self):
        for code in ('', '1234567', '123456789', 'ABCDEFGH', '００２１４９０８'):
            with self.assertRaises(ValueError):
                session_uuid(code)
