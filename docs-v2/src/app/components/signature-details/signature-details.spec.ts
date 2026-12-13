import { TestBed } from '@angular/core/testing';
import { ParseDocumentation } from '../../services/parse-documentation';
import { SignatureDetails } from './signature-details';

describe('Signature documentation', () => {
  function render(markdown: string) {
    const fixture = TestBed.createComponent(SignatureDetails);
    const type = { kind: 'Primitive', name: 'number' };
    fixture.componentRef.setInput('Signature', {
      parameters: [
        { name: 'x', type, description: 'Original X' },
        { name: 'y', type, description: 'Original Y' },
      ],
      returns: [type],
      returnDescription: 'Original result',
    });
    const docs = ParseDocumentation('## Member::Add\n' + markdown);
    fixture.componentRef.setInput('Docs', docs.members.get('Add'));
    fixture.detectChanges();
    return fixture.nativeElement as HTMLElement;
  }

  it('prefers Markdown for one parameter without hiding unrelated comments', () => {
    const view = render('### Docs::Parameters\n#### Parameter::x\n**Custom X**');
    expect(view.querySelector('dd strong')?.textContent).toBe('Custom X');
    expect(view.textContent).not.toContain('Original X');
    expect(view.textContent).toContain('Original Y');
    expect(view.textContent).toContain('Original result');
  });

  it('prefers Markdown for returns without hiding parameter comments', () => {
    const view = render('### Docs::Returns\n**Custom result**');
    expect(view.querySelector('strong')?.textContent).toBe('Custom result');
    expect(view.textContent).not.toContain('Original result');
    expect(view.textContent).toContain('Original X');
    expect(view.textContent).toContain('Original Y');
  });
});
