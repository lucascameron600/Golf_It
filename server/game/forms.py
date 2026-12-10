from django import forms

from .models import User


class JoinForm(forms.ModelForm):
    password = forms.CharField(widget=forms.PasswordInput(attrs={'autocomplete': 'new-password'}))
    email = forms.CharField(widget=forms.TextInput(attrs={'size': '30'}))

    class Meta():
        model = User
        fields = ('first_name', 'last_name', 'username', 'email', 'password')
        help_texts = {
            'username': None
        }


class LoginForm(forms.Form):
    username = forms.CharField()
    password = forms.CharField(widget=forms.PasswordInput())


class PlayerForm(forms.ModelForm):
    class Meta():
        model = User
        fields = ('style', 'ball_color', 'trail')
        widgets = {
            'style': forms.RadioSelect
        }


class AccountForm(forms.ModelForm):
    class Meta():
        model = User
        fields = ('first_name', 'last_name', 'username', 'email')
        help_texts = {
            'username': None
        }
